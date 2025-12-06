#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include <algorithm>

struct Task {
    int l;
    int r;
};

// === глобальные данные ===
static int* gArr = NULL;
static int            gN = 0;
static std::vector<Task> gTasks;               // стек задач (LIFO)
static HANDLE         gMutex = NULL;      // мьютекс для очереди/счётчиков
static HANDLE         gWorkEvent = NULL;      // manual-reset: есть работа в очереди
static HANDLE         gDoneEvent = NULL;      // manual-reset: все работы выполнены
static volatile LONG  gActive = 0;         // число потоков, которые сейчас считают
static volatile LONG  gTasksInQ = 0;         // число задач в очереди
static volatile LONG  gStopAll = 0;         // флаг завершения (после done)
static int            gThreadCnt = 0;

static const int SMALL_THRESHOLD = 1000;

// --- утилиты ввода/вывода ---
static bool read_int(FILE* f, int& out) {
    return fscanf(f, "%d", &out) == 1;
}
static void write_int(FILE* f, int v, bool space) {
    if (space) fprintf(f, " %d", v); else fprintf(f, "%d", v);
}

// --- сортировка вставками для малых участков ---
static void insertion_sort(int* a, int n) {
    for (int i = 1; i < n; ++i) {
        int x = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > x) {
            a[j + 1] = a[j];
            --j;
        }
        a[j + 1] = x;
    }
}

// --- median-of-three (возвращает значение опорного) ---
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
    WaitForSingleObject(gMutex, INFINITE);
    bool wasEmpty = (gTasksInQ == 0);
    Task t; t.l = l; t.r = r;
    gTasks.push_back(t);
    gTasksInQ++;
    // есть работа
    if (wasEmpty) SetEvent(gWorkEvent);

    ResetEvent(gDoneEvent);
    ReleaseMutex(gMutex);
}

// --- безопасное извлечение задачи из очереди; false если нет ---
static bool pop_task(Task& t) {
    bool got = false;
    WaitForSingleObject(gMutex, INFINITE);
    if (!gTasks.empty()) {
        t = gTasks.back();
        gTasks.pop_back();
        gTasksInQ--;
        if (gTasksInQ == 0) {
            ResetEvent(gWorkEvent);
        }
        got = true;
    }
    ReleaseMutex(gMutex);
    return got;
}

// --- отметка завершениЯ задачи текущим потоком ---
static void on_task_finished() {
    InterlockedDecrement(&gActive);

    WaitForSingleObject(gMutex, INFINITE);
    if (gTasksInQ == 0 && gActive == 0) {
        SetEvent(gDoneEvent);
    }
    ReleaseMutex(gMutex);
}

static void process_range(int* a, int l, int r) {
    while (true) {
        int n = r - l + 1;
        if (n <= SMALL_THRESHOLD) {
            insertion_sort(a + l, n);
            return;
        }

        int mid = l + (n >> 1);
        int pivot = median3(a[l], a[mid], a[r]);

        int i = l, j = r;
        while (i <= j) {
            while (a[i] < pivot) ++i;
            while (a[j] > pivot) --j;
            if (i <= j) {
                int tmp = a[i]; a[i] = a[j]; a[j] = tmp;
                ++i; --j;
            }
        }

        int ll = l, rr = j;
        int l2 = i, r2 = r;

        bool leftValid = (ll < rr);
        bool rightValid = (l2 < r2);

        if (leftValid && rightValid) {
            int leftSize = rr - ll + 1;
            int rightSize = r2 - l2 + 1;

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
            return;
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

        HANDLE waits[2] = { gWorkEvent, gDoneEvent };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr == WAIT_OBJECT_0 + 1) { // gDoneEvent

            if (gStopAll) break;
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

    // --- создаем синхронизаторы и пул потоков ---
    gMutex = CreateMutex(NULL, FALSE, NULL);
    gWorkEvent = CreateEvent(NULL, TRUE, FALSE, NULL); // manual-reset, nonsignaled
    gDoneEvent = CreateEvent(NULL, TRUE, FALSE, NULL); // manual-reset, nonsignaled
    if (!gMutex || !gWorkEvent || !gDoneEvent) return 2;

    gTasks.reserve(1024);

    push_task(0, gN > 0 ? gN - 1 : 0);

    std::vector<HANDLE> threads;
    threads.resize(gThreadCnt, NULL);
    for (int i = 0; i < gThreadCnt; ++i) {
        threads[i] = CreateThread(NULL, 0, worker_proc, NULL, 0, NULL);
        if (!threads[i]) return 3;
    }

    DWORD t0 = GetTickCount();

    WaitForSingleObject(gDoneEvent, INFINITE);
    DWORD t1 = GetTickCount();

    gStopAll = 1;
    SetEvent(gWorkEvent);

    WaitForMultipleObjects((DWORD)threads.size(), &threads[0], TRUE, INFINITE);
    for (size_t i = 0; i < threads.size(); ++i) CloseHandle(threads[i]);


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
