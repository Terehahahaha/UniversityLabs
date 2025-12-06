// msort.cpp
// g++ -std=gnu++11 -O2 -pipe -march=native msort.cpp -pthread -o msort
// Linux, pthreads; синхронизация: mutex + cond var; без активного ожидания.

#include <pthread.h>
#include <vector>
#include <deque>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <chrono>
#include <cstdlib>
#include <cstring>

struct Task {
    size_t from;
    size_t to;
    size_t width;
    Task(size_t f = 0, size_t t = 0, size_t w = 0) : from(f), to(t), width(w) {}
};

static std::deque<Task> task_queue;
static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  queue_cond = PTHREAD_COND_INITIALIZER;

static size_t tasks_remaining = 0;
static bool shutdown_flag = false;

static std::vector<int>* src_arr = nullptr;
static std::vector<int>* dst_arr = nullptr;

static size_t THREAD_COUNT = 0;
static size_t G_N = 0;

static const size_t MERGE_PAIRS_PER_TASK = 1024;

inline void copy_range(const std::vector<int>& src, std::vector<int>& dst, size_t l, size_t r) {
    if (r > l) std::copy(src.begin() + l, src.begin() + r, dst.begin() + l);
}

inline void merge_two(const std::vector<int>& src, std::vector<int>& dst,
    size_t l, size_t mid, size_t r)
{
    // Классическое слияние двух отсортированных половин
    size_t i = l, j = mid, k = l;
    while (i < mid && j < r) {
        if (src[i] <= src[j]) dst[k++] = src[i++];
        else                  dst[k++] = src[j++];
    }
    while (i < mid) dst[k++] = src[i++];
    while (j < r)   dst[k++] = src[j++];
}

void do_task_batch(const Task& t) {
    const std::vector<int>& S = *src_arr;
    std::vector<int>& D = *dst_arr;
    const size_t width = t.width;

    // Идём по парам блоков внутри батча
    for (size_t i = t.from; i < t.to; i += 2 * width) {
        const size_t l = i;
        const size_t mid = std::min(i + width, G_N);
        const size_t r = std::min(i + 2 * width, G_N);

        if (l >= r) continue;

        if (mid >= r) {
            // Правой половины нет — просто скопировать левую в D
            copy_range(S, D, l, r);
        }
        else {
            merge_two(S, D, l, mid, r);
        }
    }
}

void* worker_func(void* arg) {
    (void)arg;
    while (true) {
        Task task;
        bool have_task = false;

        pthread_mutex_lock(&queue_mutex);
        while (task_queue.empty() && !shutdown_flag && tasks_remaining > 0) {
            pthread_cond_wait(&queue_cond, &queue_mutex);
        }

        if (!task_queue.empty()) {
            task = task_queue.front();
            task_queue.pop_front();
            have_task = true;
        }
        else {
            // Нет задач в текущей фазе
            if (shutdown_flag) {
                pthread_mutex_unlock(&queue_mutex);
                break;
            }
            pthread_mutex_unlock(&queue_mutex);
            continue;
        }
        pthread_mutex_unlock(&queue_mutex);

        if (have_task) {
            do_task_batch(task);

            pthread_mutex_lock(&queue_mutex);
            if (tasks_remaining > 0) --tasks_remaining;
            if (tasks_remaining == 0) {
                pthread_cond_broadcast(&queue_cond);
            }
            pthread_mutex_unlock(&queue_mutex);
        }
    }
    return nullptr;
}

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    std::ifstream fin("input.txt");
    if (!fin) {
        std::cerr << "Can't open input.txt\n";
        return 1;
    }
    size_t T, N;
    if (!(fin >> T) || !(fin >> N)) {
        std::cerr << "Bad input header\n";
        return 1;
    }
    std::vector<int> a;
    a.reserve(N);
    for (size_t i = 0; i < N; ++i) {
        int x;
        if (!(fin >> x)) {
            std::cerr << "Bad input array\n";
            return 1;
        }
        a.push_back(x);
    }
    fin.close();

    THREAD_COUNT = std::max<size_t>(1, T);
    G_N = N;

    std::vector<int> b(N);
    src_arr = &a;
    dst_arr = &b;

    // === Пул потоков ===
    std::vector<pthread_t> threads(THREAD_COUNT);
    for (size_t i = 0; i < THREAD_COUNT; ++i) {
        if (pthread_create(&threads[i], nullptr, &worker_func, nullptr) != 0) {
            std::cerr << "pthread_create failed\n";
            // Акуратно завершим уже созданные
            pthread_mutex_lock(&queue_mutex);
            shutdown_flag = true;
            pthread_cond_broadcast(&queue_cond);
            pthread_mutex_unlock(&queue_mutex);
            for (size_t j = 0; j < i; ++j) pthread_join(threads[j], nullptr);
            return 1;
        }
    }

    const auto t_start = std::chrono::steady_clock::now();

    if (N > 1) {
        for (size_t width = 1; width < N; width <<= 1) {
            // Сформировать батчи
            pthread_mutex_lock(&queue_mutex);
            task_queue.clear();
            tasks_remaining = 0;

            // Сколько всего пар на проходе
            const size_t total_pairs = (N + 2 * width - 1) / (2 * width);
            // Разобьём на батчи примерно по MERGE_PAIRS_PER_TASK пар
            size_t pairs_done = 0;
            while (pairs_done < total_pairs) {
                size_t pairs_in_batch = std::min(MERGE_PAIRS_PER_TASK, total_pairs - pairs_done);
                size_t from = pairs_done * 2 * width;
                size_t to = from + pairs_in_batch * 2 * width;
                if (from >= N) break;
                if (to > N) to = N;
                task_queue.emplace_back(from, to, width);
                ++tasks_remaining;
                pairs_done += pairs_in_batch;
            }

            if (tasks_remaining == 0) {
                pthread_mutex_unlock(&queue_mutex);
                break;
            }

            pthread_cond_broadcast(&queue_cond);
            while (tasks_remaining > 0) {
                pthread_cond_wait(&queue_cond, &queue_mutex);
            }
            pthread_mutex_unlock(&queue_mutex);

            std::swap(src_arr, dst_arr);
        }
    }

    const auto t_end = std::chrono::steady_clock::now();
    const long long elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(t_end - t_start).count();

    if (src_arr != &a) {
        a.swap(*src_arr);
    }

    // Корректное завершение пула
    pthread_mutex_lock(&queue_mutex);
    shutdown_flag = true;
    pthread_cond_broadcast(&queue_cond);
    pthread_mutex_unlock(&queue_mutex);

    for (size_t i = 0; i < THREAD_COUNT; ++i) pthread_join(threads[i], nullptr);

    {
        std::ofstream fout("output.txt", std::ios::out | std::ios::binary);
        if (!fout) {
            std::cerr << "Can't open output.txt for writing\n";
            return 1;
        }
        fout << T << "\n" << N << "\n";
        static const char sp = ' ';
        for (size_t i = 0; i < N; ++i) {
            fout << a[i];
            if (i + 1 < N) fout << sp;
        }
        fout << "\n";
    }
    {
        std::ofstream ft("time.txt");
        if (!ft) {
            std::cerr << "Can't open time.txt for writing\n";
            return 1;
        }
        ft << elapsed_ms << "\n";
    }

    pthread_mutex_destroy(&queue_mutex);
    pthread_cond_destroy(&queue_cond);
    return 0;
}
