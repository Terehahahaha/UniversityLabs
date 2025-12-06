#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <deque>     // очередь задач
#include <vector>    // хэндлы потоков
#include <algorithm> // только для std::swap, но можно и вручную

struct Task { int l; int r; };

// --- Глобальные данные ---
static int* gArr = NULL;
static int              gN = 0;
static std::deque<Task> gTasks;               // FIFO/LIFO — используем как LIFO, но с возможностью push двух частей
static HANDLE           gMutex = NULL;    // мьютекс для очереди/счётчиков
static HANDLE           gWorkEvent = NULL;    // manual-reset: есть работа в очереди
static HANDLE           gDoneEvent = NULL;    // manual-reset: все работы выполнены
static volatile LONG    gActive = 0;       // число потоков, которые сейчас считают
static volatile LONG    gTasksInQ = 0;       // число задач в очереди
static volatile LONG    gStopAll = 0;       // флаг завершения (после done)
static int              gThreadCnt = 0;

static const int SMALL_THRESHOLD = 1000;
// «Очень большой» сегмент: пушим обе части, чтобы равномернее раздать работу
static const int BIG_THRESHOLD = 524288; // ~= 5e5

// --- быстрый ввод/вывод чисел через stdio ---
static bool read_int(FILE* f, int& out) { return fscanf(f, "%d", &out) == 1; }
static void write_int(FILE* f, int v, bool space) { if (space) fprintf(f, " %d", v); else fprintf(f, "%d", v); }

// --- сортировка вставками для малых участков ---
static void insertion_sort(int* a, int n) {
    for (int i = 1; i < n; ++i) {
        int x = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > x) { a[j + 1] = a[j]; --j; }
        a[j + 1] = x;
    }
}

// --- median-of-three по значениям ---
static inline int median3(int a, int b, int c) {
    if (a < b) {
        if (b < c) return b;
        else if (a < c) return c;
        else return a;
    }
    else {
        if (a < c) return a;
        else if (b < c) return c;
        else return b;
    }
}

// --- безопасное помещение задачи в очередь ---
static void push_task(int l, int r) {
    if (l >= r) return;
    WaitForSingleObject(gMutex, INFINITE);
    bool wasEmpty = (gTasksInQ == 0);
    Task t; t.l = l; t.r = r;
    gTasks.push_back(t);
    gTasksInQ++;

    // При добавлении любой новой задачи — сбрасываем "всё готово"
    ResetEvent(gDoneEvent);
    if (wasEmpty) SetEvent(gWorkEvent);
    ReleaseMutex(gMutex);
}

// --- безопасное извлечение задачи из очереди; false если нет ---
static bool pop_task(Task& t) {
    bool got = false;
    WaitForSingleObject(gMutex, INFINITE);
    if (!gTasks.empty()) {
        t = gTasks.back();              // LIFO — хорошая локальность кэша
        gTasks.pop_back();
        gTasksInQ--;
        if (gTasksInQ == 0) {
            // больше нет задач в очереди — выключим work-event,
            // потоки уснут, пока кто-то не добавит новые задачи.
            ResetEvent(gWorkEvent);
        }
        got = true;
    }
    ReleaseMutex(gMutex);
    return got;
}

// --- отметка завершения задачи текущим потоком (надёжная) ---
static void on_task_finished() {
    WaitForSingleObject(gMutex, INFINITE);
    LONG active = InterlockedDecrement(&gActive);
    if (gTasksInQ == 0 && active == 0) {
        SetEvent(gDoneEvent);
    }
    ReleaseMutex(gMutex);
}

// --- ядро быстрой сортировки для одной задачи: делит, пушит крупную часть ---
static void process_range(int* a, int l, int r) {
    for (;;) {
        int n = r - l + 1;
        if (n <= SMALL_THRESHOLD) {
            insertion_sort(a + l, n);
            return;
        }

        // Hoare partition с опорным median-of-three
        int mid = l + (n >> 1);
        int pivot = median3(a[l], a[mid], a[r]);

        int i = l, j = r;
        for (;;) {
            while (a[i] < pivot) ++i;
            while (a[j] > pivot) --j;
            if (i >= j) break;
            int tmp = a[i]; a[i] = a[j]; a[j] = tmp;
            ++i; --j;
        }

        // теперь границы подотрезков: [l..j] и [j+1..r]
        int ll = l, rr = j;
        int l2 = j + 1, r2 = r;

        bool leftValid = (ll < rr);
        bool rightValid = (l2 < r2);

        if (leftValid && rightValid) {
            int leftSize = rr - ll + 1;
            int rightSize = r2 - l2 + 1;

            // Если отрезок очень большой — отдаём обе части в очередь.
            if (n >= BIG_THRESHOLD) {
                push_task(ll, rr);
                push_task(l2, r2);
                return;
            }

            // Иначе — большую часть в очередь, меньшую продолжаем сами (tail recursion).
            if (leftSize >= rightSize) {
                push_task(ll, rr);
                l = l2; r = r2;
            }
            else {
                push_task(l2, r2);
                l = ll; r = rr;
            }
            continue;
        }
        else if (leftValid) {
            l = ll; r = rr;
            continue;
        }
        else if (rightValid) {
            l = l2; r = r2;
            continue;
        }
        else {
            return; // нечего сортировать
        }
    }
}

// --- поток-работник ---
static DWORD WINAPI worker_proc(LPVOID) {
    for (;;) {
        if (gStopAll) break;

        Task t;
        if (pop_task(t)) {
            InterlockedIncrement(&gActive);
            process_range(gArr, t.l, t.r);
            on_task_finished();
            continue;
        }

        // Нет задач прямо сейчас — подождём: либо появится работа, либо всё завершится.
        HANDLE waits[2] = { gWorkEvent, gDoneEvent };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr == WAIT_OBJECT_0 + 1) { // gDoneEvent
            if (gStopAll) break;
            // иначе — просто пробуем снова забрать задачу
        }
    }
    return 0;
}

int main() {
    // --- читаем input.txt ---
    FILE* fin = fopen("input.txt", "rb");
    if (!fin) return 1;

    if (!read_int(fin, gThreadCnt)) { fclose(fin); return 1; }
    if (!read_int(fin, gN)) { fclose(fin); return 1; }

    gArr = (int*)malloc(sizeof(int) * (size_t)gN);
    if (!gArr) { fclose(fin); return 1; }

    for (int i = 0; i < gN; ++i) {
        if (!read_int(fin, gArr[i])) { fclose(fin); free(gArr); return 1; }
    }
    fclose(fin);

    // --- создаём синхронизаторы и пул потоков ---
    gMutex = CreateMutex(NULL, FALSE, NULL);
    gWorkEvent = CreateEvent(NULL, TRUE, FALSE, NULL); // manual-reset
    gDoneEvent = CreateEvent(NULL, TRUE, FALSE, NULL); // manual-reset
    if (!gMutex || !gWorkEvent || !gDoneEvent) return 2;

    // Оценка верхней границы числа задач: примерно N / SMALL_THRESHOLD
    size_t reserve_sz = (gN > SMALL_THRESHOLD) ? (size_t)(gN / SMALL_THRESHOLD + 16) : 16;
    gTasks.clear();
    // у deque нет reserve, но пусть будет минимальная предварительная активность очереди

    // Стартовая задача — весь массив
    if (gN > 1) push_task(0, gN - 1);
    else SetEvent(gDoneEvent); // массив 0/1 — «готово» сразу

    // Создаём пул (ВСЕ сразу, по заданию)
    std::vector<HANDLE> threads;
    threads.resize(gThreadCnt, NULL);
    for (int i = 0; i < gThreadCnt; ++i) {
        threads[i] = CreateThread(NULL, 0, worker_proc, NULL, 0, NULL);
        if (!threads[i]) return 3;
    }

    // === тайминг только алгоритма: после создания пула и постановки задач ===
    DWORD t0 = GetTickCount();

    // Ждём завершения алгоритма (с защитой от редких гонок)
    for (;;) {
        WaitForSingleObject(gDoneEvent, INFINITE);
        WaitForSingleObject(gMutex, INFINITE);
        bool done = (gTasksInQ == 0 && gActive == 0);
        ReleaseMutex(gMutex);
        if (done) break;
        // если сюда попали — кто-то успел добавить задачи и сбросил gDoneEvent,
        // цикл пойдёт ждать его снова
    }

    DWORD t1 = GetTickCount();

    // Попросим все потоки корректно завершиться
    gStopAll = 1;
    SetEvent(gWorkEvent); // разбудим тех, кто спит на работе

    // Дождёмся всех потоков
    if (!threads.empty())
        WaitForMultipleObjects((DWORD)threads.size(), &threads[0], TRUE, INFINITE);
    for (size_t i = 0; i < threads.size(); ++i) if (threads[i]) CloseHandle(threads[i]);

    // --- пишем output.txt ---
    FILE* fout = fopen("output.txt", "wb");
    if (fout) {
        fprintf(fout, "%d\n", gThreadCnt);
        fprintf(fout, "%d\n", gN);
        for (int i = 0; i < gN; ++i) write_int(fout, gArr[i], i > 0);
        fprintf(fout, "\n");
        fclose(fout);
    }

    // --- пишем time.txt ---
    FILE* ftime = fopen("time.txt", "wb");
    if (ftime) {
        fprintf(ftime, "%u\n", (unsigned)(t1 - t0));
        fclose(ftime);
    }

    // --- чистка ресурсов ---
    if (gMutex) CloseHandle(gMutex);
    if (gWorkEvent) CloseHandle(gWorkEvent);
    if (gDoneEvent) CloseHandle(gDoneEvent);
    free(gArr);

    return 0;
}
