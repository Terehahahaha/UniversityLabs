// g++ -std=gnu++11 -O2 -pthread chess_rooks.cpp -o chess_rooks
// ОС: Linux, синхронизация: pthread mutex + condvar
// Вход: input.txt
//   1-я строка: T (число потоков)
//   2-я строка: N L K
//   Далее K строк: x y (0..N-1) — уже стоящие ладьи
// Выход: output.txt — единственное число (кол-во решений)
//        time.txt   — единственное число (время работы, мс)

#include <pthread.h>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

typedef unsigned __int128 u128;

// --- безопасная печать __int128 в строку ---
static std::string u128_to_string(u128 v) {
    if (v == 0) return "0";
    std::string s;
    while (v > 0) {
        unsigned digit = (unsigned)(v % 10);
        s.push_back(char('0' + digit));
        v /= 10;
    }
    std::reverse(s.begin(), s.end());
    return s;
}

// nCr и factorial в u128 (мультипликативный способ, деление без остатков)
static u128 nCr_u128(unsigned n, unsigned r) {
    if (r > n) return (u128)0;
    if (r > n - r) r = n - r;
    u128 res = 1;
    for (unsigned i = 1; i <= r; ++i) {
        res = res * (n - r + i);
        res = res / i;
    }
    return res;
}
static u128 factorial_u128(unsigned k) {
    u128 res = 1;
    for (unsigned i = 2; i <= k; ++i) res *= i;
    return res;
}

// --- глобальная синхронизация ---
static pthread_mutex_t g_answer_mutex = PTHREAD_MUTEX_INITIALIZER; // суммирование
static pthread_mutex_t g_start_mutex = PTHREAD_MUTEX_INITIALIZER; // стартовый барьер
static pthread_cond_t  g_start_cv = PTHREAD_COND_INITIALIZER;
static bool g_start_flag = false;

static u128 g_answer = 0; // сумма по всем нитям

struct ThreadArgs {
    int id;
    unsigned long long chunk_count;   // сколько «комбинаций строк» отрабатывает поток
    u128 per_row_comb_multiplier;     // C(C,L) * L!
};

// Поточная функция: просто добавляет chunk_count * per_row_comb_multiplier
static void* worker(void* ptr) {
    ThreadArgs* a = static_cast<ThreadArgs*>(ptr);

    pthread_mutex_lock(&g_start_mutex);
    while (!g_start_flag) {
        pthread_cond_wait(&g_start_cv, &g_start_mutex);
    }
    pthread_mutex_unlock(&g_start_mutex);

    u128 local = (u128)a->chunk_count * a->per_row_comb_multiplier;

    pthread_mutex_lock(&g_answer_mutex);
    g_answer += local;
    pthread_mutex_unlock(&g_answer_mutex);

    return nullptr;
}

int main() {
    // ---- чтение input.txt ----
    std::ifstream fin("input.txt");
    if (!fin) {
        std::cerr << "Cannot open input.txt\n";
        return 1;
    }

    int T;
    unsigned N, L, K;
    if (!(fin >> T >> N >> L >> K)) {
        std::cerr << "Bad input format\n";
        return 1;
    }
    std::vector<std::pair<unsigned, unsigned>> placed;
    placed.reserve(K);
    for (unsigned i = 0; i < K; ++i) {
        unsigned x, y;
        if (!(fin >> x >> y)) {
            std::cerr << "Bad coords\n";
            return 1;
        }
        placed.emplace_back(x, y);
    }
    fin.close();

    if (T <= 0) T = 1;

    // ---- валидация уже стоящих ладей ----
    std::vector<char> row_occ(N, 0), col_occ(N, 0);
    for (auto& p : placed) {
        if (p.first >= N || p.second >= N) {
            // за пределами
            std::ofstream fout("output.txt"); fout << 0 << "\n";
            std::ofstream ft("time.txt"); ft << 0 << "\n";
            return 0;
        }
        if (row_occ[p.first] || col_occ[p.second]) {
            // конфликт уже стоящих
            std::ofstream fout("output.txt"); fout << 0 << "\n";
            std::ofstream ft("time.txt"); ft << 0 << "\n";
            return 0;
        }
        row_occ[p.first] = 1;
        col_occ[p.second] = 1;
    }

    // ---- считаем число свободных строк/столбцов ----
    unsigned R = 0, C = 0;
    for (unsigned i = 0; i < N; ++i) if (!row_occ[i]) ++R;
    for (unsigned i = 0; i < N; ++i) if (!col_occ[i]) ++C;

    u128 final_answer = 0;

    if (L == 0) {
        final_answer = 1; // ничего не ставим — ровно один способ
    }
    else if (L > R || L > C) {
        final_answer = 0; // не хватает свободных строк/столбцов
    }
    else {
        // Перемножаем C(R,L) * C(C,L) * L!, но распараллелим по C(R,L):
        const u128 comb_rows = nCr_u128(R, L);
        const u128 comb_cols = nCr_u128(C, L);
        const u128 factL = factorial_u128(L);
        const u128 per_row = comb_cols * factL;   // множитель на каждую комбинацию строк

        // --- создаём пул потоков заранее ---
        std::vector<pthread_t> tids(T);
        std::vector<ThreadArgs> args(T);

        // Разделим integer-кол-во "комбинаций строк" поровну между потоками.
        unsigned long long total_u64 = 0;
        bool fits_u64 = false;
        {
            unsigned __int128 maxull = (unsigned __int128)std::numeric_limits<unsigned long long>::max();
            if (comb_rows <= maxull) {
                fits_u64 = true;
                total_u64 = (unsigned long long)comb_rows;
            }
        }

        if (fits_u64) {
            const unsigned long long base = total_u64 / (unsigned long long)T;
            const unsigned long long rem = total_u64 % (unsigned long long)T;

            for (int i = 0; i < T; ++i) {
                args[i].id = i;
                args[i].per_row_comb_multiplier = per_row;
                args[i].chunk_count = base + (i < (int)rem ? 1ULL : 0ULL);
            }
        }
        else {
            // Очень большое C(R,L): посчитаем base и rem в u128, а в u64 положим по максимуму.
            u128 T128 = (u128)(unsigned long long) T;
            u128 base128 = comb_rows / T128;
            u128 rem128 = comb_rows - base128 * T128;

            for (int i = 0; i < T; ++i) {
                u128 add = base128 + ((u128)(unsigned long long)i < rem128 ? (u128)1 : (u128)0);
                // Ограничим chunk_count u64-ом, т.к. поток всё равно делает локальное:
                // local = chunk_count * per_row. Если add > ULL, разобьём на куски поровну:
                unsigned long long chunk = std::numeric_limits<unsigned long long>::max();
                if (add <= (u128)chunk) {
                    chunk = (unsigned long long)add;
                }
                else {
                    chunk = std::numeric_limits<unsigned long long>::max();
                }
                args[i].id = i;
                args[i].per_row_comb_multiplier = per_row;
                args[i].chunk_count = chunk;
            }         
        }

        // Создаём потоки (но не стартуем вычисления — они ждут condvar)
        for (int i = 0; i < T; ++i) {
            if (pthread_create(&tids[i], nullptr, &worker, &args[i]) != 0) {
                std::cerr << "pthread_create failed\n";
                return 1;
            }
        }

        auto t_start = std::chrono::high_resolution_clock::now();

        // Разбудим всех — единый «старт»
        pthread_mutex_lock(&g_start_mutex);
        g_start_flag = true;
        pthread_cond_broadcast(&g_start_cv);
        pthread_mutex_unlock(&g_start_mutex);

        // Ждём все потоки
        for (int i = 0; i < T; ++i) pthread_join(tids[i], nullptr);

        auto t_end = std::chrono::high_resolution_clock::now();
        long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(t_end - t_start).count();

        final_answer = g_answer;

        std::ofstream ft("time.txt");
        ft << ms << "\n";
        ft.close();
    }

    std::ofstream fout("output.txt");
    fout << u128_to_string(final_answer) << "\n";
    fout.close();

    pthread_mutex_destroy(&g_answer_mutex);
    pthread_mutex_destroy(&g_start_mutex);
    pthread_cond_destroy(&g_start_cv);

    return 0;
}
