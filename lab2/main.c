#define _POSIX_C_SOURCE 200809L

#include <stddef.h>
#include <stdint.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>

#define MAX_N       200000000U
#define DEFAULT_N   100000000U
#define MAX_THREADS 1024U

#define OUT(fd, lit) out((fd), (lit), sizeof(lit) - 1)

typedef struct {
    const int32_t *arr;
    size_t start;
    size_t end;
    int32_t min_val;
    int32_t max_val;
    char pad[32];
} ThreadArgs;

static int32_t data[MAX_N];
static pthread_t threads[MAX_THREADS];
static ThreadArgs args[MAX_THREADS];

static void out(int fd, const char *s, size_t len) {
    if (write(fd, s, len) < 0) {}
}

static void find_minmax(const int32_t *arr, size_t start, size_t end,
                        int32_t *out_min, int32_t *out_max) {
    int32_t mn = arr[start];
    int32_t mx = arr[start];

    for (size_t i = start + 1; i < end; i++) {
        int32_t v = arr[i];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }

    *out_min = mn;
    *out_max = mx;
}

static void *thread_worker(void *arg) {
    ThreadArgs *a = (ThreadArgs *)arg;
    if (a->start < a->end) {
        find_minmax(a->arr, a->start, a->end, &a->min_val, &a->max_val);
    }
    return NULL;
}

static void fill_array(int32_t *arr, size_t n) {
    uint32_t x = 0x12345678U;
    for (size_t i = 0; i < n; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        arr[i] = (int32_t)x;
    }
}

static int parse_size(const char *s, size_t max_val, size_t *res) {
    if (!s || !s[0]) return -1;
    size_t v = 0;
    for (size_t i = 0; s[i] != '\0'; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        size_t d = (size_t)(s[i] - '0');
        if (v > (max_val - d) / 10U) return -1;
        v = 10U * v + d;
    }
    if (v == 0) return -1;
    *res = v;
    return 0;
}

static long long now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    return (long long)ts.tv_sec * 1000000000LL + (long long)ts.tv_nsec;
}

static void put_num(unsigned long long v) {
    char b[20];
    int i = 20;
    if (v == 0) b[--i] = '0';
    while (v > 0) {
        b[--i] = (char)('0' + v % 10ULL);
        v /= 10ULL;
    }
    out(1, b + i, (size_t)(20 - i));
}

static void put_int(int32_t v) {
    if (v < 0) {
        OUT(1, "-");
        put_num((unsigned long long)(-(long long)v));
    } else {
        put_num((unsigned long long)v);
    }
}

static void put_ms(unsigned long long ns) {
    put_num(ns / 1000000ULL);
    OUT(1, ".");
    unsigned long long frac = (ns / 1000ULL) % 1000ULL;
    char f[3] = {
        (char)('0' + frac / 100ULL),
        (char)('0' + (frac / 10ULL) % 10ULL),
        (char)('0' + frac % 10ULL)
    };
    out(1, f, 3);
}

int main(int argc, char *argv[]) {
    size_t num_threads = 0;
    size_t n = DEFAULT_N;

    if ((argc != 3 && argc != 4) ||
        argv[1][0] != '-' || argv[1][1] != 't' || argv[1][2] != '\0') {
        OUT(2, "usage: ./lab2 -t <threads> [size]\n");
        return 1;
    }
    if (parse_size(argv[2], MAX_THREADS, &num_threads) != 0 ||
        (argc == 4 && parse_size(argv[3], MAX_N, &n) != 0)) {
        OUT(2, "invalid arguments\n");
        return 1;
    }

    fill_array(data, n);

    int32_t seq_min = 0, seq_max = 0;
    long long t0 = now_ns();
    find_minmax(data, 0, n, &seq_min, &seq_max);
    long long t1 = now_ns();
    if (t0 < 0 || t1 < 0) {
        OUT(2, "clock error\n");
        return 1;
    }

    OUT(1, "sequential: min="); put_int(seq_min);
    OUT(1, " max=");            put_int(seq_max);
    OUT(1, " time_ms=");        put_ms((unsigned long long)(t1 - t0));
    OUT(1, "\n");

    size_t chunk = n / num_threads;
    size_t rem = n % num_threads;
    size_t next = 0, created = 0;
    int failed = 0;

    long long tp0 = now_ns();

    for (size_t i = 0; i < num_threads; i++) {
        size_t block = chunk + ((i < rem) ? 1U : 0U);
        args[i].arr = data;
        args[i].start = next;
        args[i].end = next + block;
        next += block;

        if (pthread_create(&threads[i], NULL, thread_worker, &args[i]) != 0) {
            failed = 1;
            break;
        }
        created++;
    }

    for (size_t i = 0; i < created; i++) {
        if (pthread_join(threads[i], NULL) != 0) failed = 1;
    }

    if (failed) {
        OUT(2, "thread error\n");
        return 1;
    }

    int32_t par_min = 0, par_max = 0;
    int init = 0;
    for (size_t i = 0; i < created; i++) {
        if (args[i].start == args[i].end) continue;
        if (!init) {
            par_min = args[i].min_val;
            par_max = args[i].max_val;
            init = 1;
        } else {
            if (args[i].min_val < par_min) par_min = args[i].min_val;
            if (args[i].max_val > par_max) par_max = args[i].max_val;
        }
    }

    long long tp1 = now_ns();
    if (tp0 < 0 || tp1 < 0) {
        OUT(2, "clock error\n");
        return 1;
    }

    OUT(1, "parallel: threads="); put_num((unsigned long long)num_threads);
    OUT(1, " min=");              put_int(par_min);
    OUT(1, " max=");              put_int(par_max);
    OUT(1, " time_ms=");          put_ms((unsigned long long)(tp1 - tp0));

    if (par_min == seq_min && par_max == seq_max) {
        OUT(1, "\n");
        return 0;
    }
    OUT(1, " mismatch\n");
    return 1;
}
