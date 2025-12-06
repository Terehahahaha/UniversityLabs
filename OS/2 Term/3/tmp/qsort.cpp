#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <deque>     // очередь задач
#include <vector>    // хэндлы потоков
#include <algorithm>

struct Task { int l; int r; };

// --- √лобальные данные ---
static int* gArr = NULL;
static int              gN = 0;
static std::deque<Task> gTasks;               // FIFO/LIFO Ч используем как LIFO, но с возможностью push двух частей
static HANDLE           gMutex = NULL;    // мьютекс дл€ очереди/счЄтчиков
static HANDLE           gWorkEvent = NULL;    // manual-reset: есть работа в очереди
static HANDLE           gDoneEvent = NULL;    // manual-reset: все работы выполнены
static volatile LONG    gActive = 0;       // число потоков, которые сейчас считают
static volatile LONG    gTasksInQ = 0;       // число задач в очереди
static volatile LONG    gStopAll = 0;       // флаг завершени€ (после done)
static int              gThreadCnt = 0;

static const int SMALL_THRESHOLD = 1000;
static const int BIG_THRESHOLD = 524288;

static bool read_int(FILE* f, int& out) { return fscanf(f, "%d", &out) == 1; }
static void write_int(FILE* f, int v, bool space) { if (space) fprintf(f, " %d", v); else fprintf(f, "%d", v); }

// --- сортировка вставками дл€ малых участков ---
static void insertion_sort(int* a, int n) {
    for (int i = 1; i < n; ++i) {
        int x = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > x) { a[j + 1] = a[j]; --j; }
        a[j + 1] = x;
    }
}

// --- median-of-three по значени€м ---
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

// --- помещение задачи в очередь ---
static void push_task(int l, int r) {
    if (l >= r) return;
    WaitForSingleObject(gMutex, INFINITE);
    bool wasEmpty = (gTasksInQ == 0);
    Task t; t.l = l; t.r = r;
    gTasks.push_back(t);
    gTasksInQ++;

    // ѕри добавлении любой новой задачи Ч сбрасываем "всЄ готово"
    ResetEvent(gDoneEvent);
    if (wasEmpty) SetEvent(gWorkEvent);
    ReleaseMutex(gMutex);
}

// --- извлечение задачи из очереди ---
static bool pop_task(Task& t) {
    bool got = false;
    WaitForSingleObject(gMutex, INFINITE);
    if (!gTasks.empty()) {
        t = gTasks.back();
        gTasks.pop_back();
        gTasksInQ--;
        if (gTasksInQ == 0) {
            // больше нет задач в очереди Ч выключим work-event, потоки уснут пока кто-то не добавит новые задачи
            ResetEvent(gWorkEvent);
        }
        got = true;
    }
    ReleaseMutex(gMutex);
    return got;
}

// --- отметка завершени€ задачи текущим потоком ---
static void on_task_finished() {
    WaitForSingleObject(gMutex, INFINITE);
    LONG active = InterlockedDecrement(&gActive);
    if (gTasksInQ == 0 && active == 0) {
        SetEvent(gDoneEvent);
    }
    ReleaseMutex(gMutex);
}

// --- €дро быстрой сортировки дл€ одной задачи: делит, пушит крупную часть ---
static void process_range(int* a, int l, int r) {
    for (;;) {
        int n = r - l + 1;
        if (n <= SMALL_THRESHOLD) {
            insertion_sort(a + l, n);
            return;
        }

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

            // ≈сли отрезок очень большой Ч отдаЄм обе части в очередь.
            if (n >= BIG_THRESHOLD) {
                push_task(ll, rr);
                push_task(l2, r2);
                return;
            }

            // »наче Ч большую часть в очередь, меньшую продолжаем сами (tail recursion).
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

        // Ќет задач пр€мо сейчас Ч подождЄм: либо по€витс€ работа, либо всЄ завершитс€
        HANDLE waits[2] = { gWorkEvent, gDoneEvent };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr == WAIT_OBJECT_0 + 1) {
            if (gStopAll) break;
        }
    }
    return 0;
}

int main() {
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

    // --- создаЄм синхронизаторы и пул потоков ---
    gMutex = CreateMutex(NULL, FALSE, NULL);
    gWorkEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    gDoneEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!gMutex || !gWorkEvent || !gDoneEvent) return 2;

    // ќценка верхней границы числа задач: примерно N / SMALL_THRESHOLD
    size_t reserve_sz = (gN > SMALL_THRESHOLD) ? (size_t)(gN / SMALL_THRESHOLD + 16) : 16;
    gTasks.clear();

    // —тартова€ задача Ч весь массив
    if (gN > 1) push_task(0, gN - 1);
    else SetEvent(gDoneEvent);

    std::vector<HANDLE> threads;
    threads.resize(gThreadCnt, NULL);
    for (int i = 0; i < gThreadCnt; ++i) {
        threads[i] = CreateThread(NULL, 0, worker_proc, NULL, 0, NULL);
        if (!threads[i]) return 3;
    }

    DWORD t0 = GetTickCount();

    // ∆дЄм завершени€ алгоритма
    for (;;) {
        WaitForSingleObject(gDoneEvent, INFINITE);
        WaitForSingleObject(gMutex, INFINITE);
        bool done = (gTasksInQ == 0 && gActive == 0);
        ReleaseMutex(gMutex);
        if (done) break;
    }

    DWORD t1 = GetTickCount();

    gStopAll = 1;
    SetEvent(gWorkEvent);

    // ƒождЄмс€ всех потоков
    if (!threads.empty())
        WaitForMultipleObjects((DWORD)threads.size(), &threads[0], TRUE, INFINITE);
    for (size_t i = 0; i < threads.size(); ++i) if (threads[i]) CloseHandle(threads[i]);

    FILE* fout = fopen("output.txt", "wb");
    if (fout) {
        fprintf(fout, "%d\n", gThreadCnt);
        fprintf(fout, "%d\n", gN);
        for (int i = 0; i < gN; ++i) write_int(fout, gArr[i], i > 0);
        fprintf(fout, "\n");
        fclose(fout);
    }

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
