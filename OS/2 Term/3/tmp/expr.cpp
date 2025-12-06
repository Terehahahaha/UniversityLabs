// expr.cpp
// ОС - Linux, синхронизация - Semaphore
#include <bits/stdc++.h>
#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <errno.h>

using namespace std;

int Tthreads = 1;
int Nval = 2;

sem_t start_sem;   // для синхронного старта всех потоков
sem_t result_sem;  // бинарный семафор для защиты глобального результата

unsigned long long global_result = 0;

struct ThreadArg {
    int id;
};

static inline unsigned long to_ms(const struct timespec &a) {
    return (unsigned long)a.tv_sec * 1000UL + (unsigned long)(a.tv_nsec / 1000000UL);
}

// рекурсивный подсчёт partitions(rem, maxPart) с мемоизацией
unsigned long long count_partitions_memo(int rem, int maxPart, unordered_map<int, unsigned long long> &memo) {
    if (rem == 0) return 1ULL;
    if (maxPart <= 0) return 0ULL;
    if (rem < 0) return 0ULL;

    int key = (rem << 8) | maxPart;
    auto it = memo.find(key);
    if (it != memo.end()) return it->second;

    unsigned long long res = count_partitions_memo(rem, maxPart - 1, memo);
    if (maxPart <= rem) {
        res += count_partitions_memo(rem - maxPart, maxPart, memo);
    }
    memo.emplace(key, res);
    return res;
}

void* thread_func(void* arg) {
    ThreadArg *targ = (ThreadArg*) arg;
    int id = targ->id;

    // Ждём сигнала старта
    sem_wait(&start_sem);

    unordered_map<int, unsigned long long> memo;
    unsigned long long local_sum = 0ULL;

    // раздача задач round-robin: (k-1) % T == id
    for (int k = 1; k <= Nval - 1; ++k) {
        if (((k - 1) % Tthreads) != id) continue;
        int rem = Nval - k;
        if (rem < 0) continue;
        int maxPart = min(k, rem);
        local_sum += count_partitions_memo(rem, maxPart, memo);
    }

    // добавить в глобальный результат
    sem_wait(&result_sem);
    global_result += local_sum;
    sem_post(&result_sem);

    return nullptr;
}

int main() {
    ifstream fin("input.txt");
    if (!fin.is_open()) {
        cerr << "Cannot open input.txt\n";
        return 1;
    }
    if (!(fin >> Tthreads)) {
        cerr << "Failed to read T\n";
        return 1;
    }
    if (!(fin >> Nval)) {
        cerr << "Failed to read N\n";
        return 1;
    }
    fin.close();

    if (Tthreads <= 0) Tthreads = 1;
    if (Nval < 2) {
        cerr << "N must be >=2\n";
        return 1;
    }

    // инициализация семафоров
    sem_init(&start_sem, 0, 0);
    sem_init(&result_sem, 0, 1);

    // создаём потоки
    vector<pthread_t> tids(Tthreads);
    vector<ThreadArg> args(Tthreads);
    for (int i = 0; i < Tthreads; ++i) {
        args[i].id = i;
        int rc = pthread_create(&tids[i], nullptr, thread_func, (void*)&args[i]);
        if (rc != 0) {
            cerr << "pthread_create failed: " << strerror(rc) << "\n";
            return 1;
        }
    }

    struct timespec tstart, tend;
    clock_gettime(CLOCK_MONOTONIC, &tstart);

    // пускаем все потоки
    for (int i = 0; i < Tthreads; ++i) sem_post(&start_sem);

    // ждём завершения всех потоков
    for (int i = 0; i < Tthreads; ++i) {
        pthread_join(tids[i], nullptr);
    }

    clock_gettime(CLOCK_MONOTONIC, &tend);
    unsigned long elapsed_ms = to_ms(tend) - to_ms(tstart);

    ofstream fout("output.txt");
    fout << Tthreads << "\n" << Nval << "\n" << global_result << "\n";
    fout.close();

    ofstream ftime("time.txt");
    ftime << elapsed_ms << "\n";
    ftime.close();

    sem_destroy(&start_sem);
    sem_destroy(&result_sem);

    return 0;
}