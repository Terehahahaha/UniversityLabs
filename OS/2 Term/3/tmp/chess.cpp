// g++ -std=gnu++11 -O2 -pthread chess.cpp -o chess
// ОС - Linux, синхронизация - любые объекты, фигура - ладья
// Вход: input.txt
//   1-я строка: T (число потоков)
//   2-я строка: N L K
//   Далее K строк: x y (0..N-1) — уже стоящие ладьи
// Выход: output.txt — единственное число (кол-во решений)
//        time.txt   — единственное число (время работы, мс)

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

typedef unsigned __int128 u128;

static void u128_to_str(u128 v, char* out_buf, size_t buf_sz) {
    if (buf_sz == 0) return;
    if (v == 0) { if (buf_sz >= 2) { out_buf[0] = '0'; out_buf[1] = '\0'; } else { out_buf[0] = '\0'; } return; }
    char tmp[64];
    int p = 0;
    while (v > 0 && p < (int)sizeof(tmp)) {
        unsigned d = (unsigned)(v % 10);
        tmp[p++] = (char)('0' + d);
        v /= 10;
    }
    int i = 0;
    while (p > 0 && (size_t)i + 1 < buf_sz) out_buf[i++] = tmp[--p];
    out_buf[i] = '\0';
}

static u128 nCr_u128(unsigned n, unsigned r) {
    if (r > n) return (u128)0;
    if (r > n - r) r = n - r;
    u128 res = 1;
    for (unsigned i = 1; i <= r; ++i) {
        res = res * (u128)(n - r + i);
        res = res / (u128)i;
    }
    return res;
}
static u128 factorial_u128(unsigned k) {
    u128 res = 1;
    for (unsigned i = 2; i <= k; ++i) res *= (u128)i;
    return res;
}

// -------- глобальная синхронизация --------
static pthread_mutex_t g_answer_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_start_mutex  = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_start_cv     = PTHREAD_COND_INITIALIZER;
static int g_start_flag = 0;

static u128 g_answer = 0;

typedef struct {
    int id;
    u128 chunk;     // сколько "комбинаций строк" обрабатывает поток
    u128 per_row;   // множитель C(C,L)*L!
} ThreadArgs;

static void* worker(void* arg) {
    ThreadArgs* a = (ThreadArgs*)arg;

    // ждем общего старта
    pthread_mutex_lock(&g_start_mutex);
    while (!g_start_flag) {
        pthread_cond_wait(&g_start_cv, &g_start_mutex);
    }
    pthread_mutex_unlock(&g_start_mutex);

    // локальный вклад
    u128 local = a->chunk * a->per_row;

    pthread_mutex_lock(&g_answer_mutex);
    g_answer += local;
    pthread_mutex_unlock(&g_answer_mutex);

    return NULL;
}

// безопасная запись "0" и "0" при фатальной ошибке ввода
static void write_zero_outputs(void) {
    FILE* f1 = fopen("output.txt", "w");
    if (f1) { fputs("0\n", f1); fclose(f1); }
    FILE* f2 = fopen("time.txt", "w");
    if (f2) { fputs("0\n", f2); fclose(f2); }
}

int main(void) {
    FILE* fin = fopen("input.txt", "r");
    if (!fin) { write_zero_outputs(); return 0; }

    int T;
    unsigned N, L, K;
    if (fscanf(fin, "%d", &T) != 1) { fclose(fin); write_zero_outputs(); return 0; }
    if (fscanf(fin, "%u %u %u", &N, &L, &K) != 3) { fclose(fin); write_zero_outputs(); return 0; }

    if (T <= 0) T = 1;

    uint8_t* row_occ = (uint8_t*)calloc(N ? N : 1, 1);
    uint8_t* col_occ = (uint8_t*)calloc(N ? N : 1, 1);
    if (!row_occ || !col_occ) { fclose(fin); free(row_occ); free(col_occ); write_zero_outputs(); return 0; }

    int bad = 0;
    for (unsigned i = 0; i < K; ++i) {
        unsigned x, y;
        if (fscanf(fin, "%u %u", &x, &y) != 2) { bad = 1; break; }
        if (x >= N || y >= N) { bad = 1; break; }
        if (row_occ[x] || col_occ[y]) { bad = 1; break; }
        row_occ[x] = 1; col_occ[y] = 1;
    }
    fclose(fin);


    pthread_t* tids = (pthread_t*)malloc(sizeof(pthread_t) * (size_t)T);
    ThreadArgs* args = (ThreadArgs*)malloc(sizeof(ThreadArgs) * (size_t)T);
    if (!tids || !args) {
        free(row_occ); free(col_occ);
        free(tids); free(args);
        write_zero_outputs();
        return 0;
    }
    for (int i = 0; i < T; ++i) {
        args[i].id = i;
        args[i].chunk = 0;
        args[i].per_row = 0;
        if (pthread_create(&tids[i], NULL, worker, &args[i]) != 0) {
            // если не удалось — всё равно корректно закроем уже созданные
            for (int j = 0; j < i; ++j) pthread_join(tids[j], NULL);
            free(row_occ); free(col_occ); free(tids); free(args);
            write_zero_outputs();
            return 0;
        }
    }

    // --- подготавливаем вычисление формулы ---
    u128 comb_rows = 0, comb_cols = 0, factL = 1, per_row = 0;
    u128 final_answer = 0;

    if (bad) {
        // некорректные K-ладьи -> 0 решений
        comb_rows = 0; per_row = 0; final_answer = 0;
        for (int i = 0; i < T; ++i) { args[i].chunk = 0; args[i].per_row = 0; }
    } else {
        unsigned R = 0, C = 0;
        for (unsigned i = 0; i < N; ++i) if (!row_occ[i]) ++R;
        for (unsigned i = 0; i < N; ++i) if (!col_occ[i]) ++C;

        if (L == 0) {
            // 1 способ — ничего не добавляем
            comb_rows = 1; comb_cols = 1; factL = 1; per_row = 1;
            for (int i = 0; i < T; ++i) { args[i].chunk = (i == 0) ? (u128)1 : (u128)0; args[i].per_row = per_row; }
        } else if (L > R || L > C) {
            // не хватает строк/столбцов -> 0 решений
            comb_rows = 0; per_row = 0; final_answer = 0;
            for (int i = 0; i < T; ++i) { args[i].chunk = 0; args[i].per_row = 0; }
        } else {
            comb_rows = nCr_u128(R, L);
            comb_cols = nCr_u128(C, L);
            factL = factorial_u128(L);
            per_row = comb_cols * factL;

            // равномерно распределим comb_rows по потокам
            // comb_rows может быть большим — используем деление в u128
            u128 T128 = (u128)(unsigned long long)T;
            u128 base = comb_rows / T128;
            u128 rem  = comb_rows - base * T128;

            for (int i = 0; i < T; ++i) {
                u128 extra = ((u128)(unsigned long long)i < rem) ? (u128)1 : (u128)0;
                args[i].chunk = base + extra;
                args[i].per_row = per_row;
            }
        }
    }

    free(row_occ); free(col_occ);

    struct timespec ts1, ts2;
    clock_gettime(CLOCK_MONOTONIC, &ts1);

    // даём старт всем потокам
    pthread_mutex_lock(&g_start_mutex);
    g_start_flag = 1;
    pthread_cond_broadcast(&g_start_cv);
    pthread_mutex_unlock(&g_start_mutex);

    // ждём всех
    for (int i = 0; i < T; ++i) pthread_join(tids[i], NULL);

    clock_gettime(CLOCK_MONOTONIC, &ts2);
    long long ms = (long long)( (ts2.tv_sec - ts1.tv_sec) * 1000LL +
                                (ts2.tv_nsec - ts1.tv_nsec) / 1000000LL );

    free(tids); free(args);

    final_answer = g_answer;

    char buf[64];
    u128_to_str(final_answer, buf, sizeof(buf));
    FILE* f1 = fopen("output.txt", "w");
    if (f1) { fputs(buf, f1); fputc('\n', f1); fclose(f1); }

    FILE* f2 = fopen("time.txt", "w");
    if (f2) { fprintf(f2, "%lld\n", ms); fclose(f2); }

    // чистим синхрообъекты
    pthread_mutex_destroy(&g_answer_mutex);
    pthread_mutex_destroy(&g_start_mutex);
    pthread_cond_destroy(&g_start_cv);

    return 0;
}