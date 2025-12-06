// msort.cpp
// g++ -std=c++11 -O2 msort.cpp -pthread -o msort

#include <pthread.h>
#include <vector>
#include <deque>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <chrono>
#include <cstdlib>

struct Task {
    size_t l;
    size_t mid;
    size_t r;
    Task(size_t _l=0, size_t _mid=0, size_t _r=0) : l(_l), mid(_mid), r(_r) {}
};

static std::deque<Task> task_queue;
static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t queue_cond = PTHREAD_COND_INITIALIZER;

static size_t tasks_remaining = 0; // количество задач, которые ещё должны быть выполнены в текущем шаге
static bool shutdown_flag = false;

static std::vector<int> *src_arr = nullptr;
static std::vector<int> *dst_arr = nullptr;
static size_t G_N = 0;

static size_t THREAD_COUNT = 0;

void merge_range(const std::vector<int> &src, std::vector<int> &dst, size_t l, size_t mid, size_t r) {
    size_t i = l, j = mid, k = l;
    while (i < mid && j < r) {
        if (src[i] <= src[j]) dst[k++] = src[i++];
        else dst[k++] = src[j++];
    }
    while (i < mid) dst[k++] = src[i++];
    while (j < r) dst[k++] = src[j++];
}

void *worker_func(void *arg) {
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
        } else {
            if (shutdown_flag || tasks_remaining == 0) {
                pthread_mutex_unlock(&queue_mutex);
                if (shutdown_flag) break;
                continue;
            }
        }
        pthread_mutex_unlock(&queue_mutex);

        if (have_task) {
            std::vector<int> *s = src_arr;
            std::vector<int> *d = dst_arr;
            merge_range(*s, *d, task.l, task.mid, task.r);

            pthread_mutex_lock(&queue_mutex);
            if (tasks_remaining > 0) tasks_remaining--;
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
    if (!fin.is_open()) {
        std::cerr << "Can't open input.txt\n";
        return 1;
    }
    size_t T;
    size_t N;
    if (!(fin >> T)) { std::cerr << "Bad input\n"; return 1; }
    if (!(fin >> N)) { std::cerr << "Bad input\n"; return 1; }
    std::vector<int> a;
    a.reserve(N);
    for (size_t i = 0; i < N; ++i) {
        int x;
        if (!(fin >> x)) { std::cerr << "Bad input array\n"; return 1; }
        a.push_back(x);
    }
    fin.close();

    THREAD_COUNT = T;
    G_N = N;

    std::vector<int> b(N);

    src_arr = &a;
    dst_arr = &b;
    std::vector<pthread_t> threads;
    threads.resize(THREAD_COUNT);
    for (size_t i = 0; i < THREAD_COUNT; ++i) {
        if (pthread_create(&threads[i], nullptr, &worker_func, nullptr) != 0) {
            std::cerr << "Failed to create thread\n";
            pthread_mutex_lock(&queue_mutex);
            shutdown_flag = true;
            pthread_cond_broadcast(&queue_cond);
            pthread_mutex_unlock(&queue_mutex);
            for (size_t j = 0; j < i; ++j) pthread_join(threads[j], nullptr);
            return 1;
        }
    }

    auto t_start = std::chrono::steady_clock::now();

    if (N > 1) {
        size_t width = 1;
        while (width < N) {
            pthread_mutex_lock(&queue_mutex);
            task_queue.clear();
            tasks_remaining = 0;
            for (size_t i = 0; i < N; i += 2 * width) {
                size_t l = i;
                size_t mid = std::min(i + width, N);
                size_t r = std::min(i + 2 * width, N);
                if (mid >= r) {
                    if (l < r) {
                        task_queue.emplace_back(l, mid, r);
                        tasks_remaining++;
                    }
                } else {
                    task_queue.emplace_back(l, mid, r);
                    tasks_remaining++;
                }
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

            width *= 2;
        }
    }

    auto t_end = std::chrono::steady_clock::now();
    long long elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t_end - t_start).count();

    if (src_arr != &a) {
        a = *src_arr;
    }

    pthread_mutex_lock(&queue_mutex);
    shutdown_flag = true;
    pthread_cond_broadcast(&queue_cond);
    pthread_mutex_unlock(&queue_mutex);

    for (size_t i = 0; i < THREAD_COUNT; ++i) {
        pthread_join(threads[i], nullptr);
    }

    std::ofstream fout("output.txt");
    if (!fout.is_open()) {
        std::cerr << "Can't open output.txt for writing\n";
        return 1;
    }
    fout << T << "\n";
    fout << N << "\n";
    for (size_t i = 0; i < N; ++i) {
        fout << a[i];
        if (i + 1 < N) fout << " ";
    }
    fout << "\n";
    fout.close();
    std::ofstream ft("time.txt");
    if (!ft.is_open()) {
        std::cerr << "Can't open time.txt for writing\n";
        return 1;
    }
    ft << elapsed_ms << "\n";
    ft.close();

    pthread_mutex_destroy(&queue_mutex);
    pthread_cond_destroy(&queue_cond);

    return 0;
}