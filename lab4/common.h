#ifndef COMMON_H
#define COMMON_H

#include <errno.h>
#include <stddef.h>
#include <unistd.h>
#include "contracts.h"

#define PARSE_OK     1
#define PARSE_END    0
#define PARSE_BAD   -1
#define PARSE_RANGE -2

static inline void out_str(int fd, const char *s) {
    size_t len = 0;
    while (s[len] != '\0') len++;
    while (len > 0) {
        ssize_t w = write(fd, s, len);
        if (w < 0) {
            if (errno == EINTR) continue;
            return;
        }
        s += w;
        len -= (size_t)w;
    }
}

static inline void out_uint(int fd, unsigned long long v) {
    char buf[24];
    int pos = (int)sizeof(buf) - 1;
    buf[pos] = '\0';
    do {
        buf[--pos] = (char)('0' + v % 10ULL);
        v /= 10ULL;
    } while (v > 0);
    out_str(fd, buf + pos);
}

static inline void out_int(int fd, long long v) {
    if (v < 0) {
        out_str(fd, "-");
        out_uint(fd, (unsigned long long)(-(v + 1)) + 1ULL);
    } else {
        out_uint(fd, (unsigned long long)v);
    }
}

static inline void out_float(int fd, float val) {
    double v = (double)val;
    if (v != v) { out_str(fd, "nan"); return; }
    if (v < 0.0) { out_str(fd, "-"); v = -v; }
    if (v > 1e18) { out_str(fd, "inf"); return; }

    unsigned long long ip = (unsigned long long)v;
    unsigned long long fp = (unsigned long long)((v - (double)ip) * 1000000.0 + 0.5);
    if (fp >= 1000000ULL) { ip++; fp -= 1000000ULL; }

    out_uint(fd, ip);
    out_str(fd, ".");
    char d[7];
    for (int i = 5; i >= 0; i--) {
        d[i] = (char)('0' + fp % 10ULL);
        fp /= 10ULL;
    }
    d[6] = '\0';
    out_str(fd, d);
}

static char in_buf[4096];
static size_t in_pos = 0, in_len = 0;

static inline int in_getc(void) {
    if (in_pos == in_len) {
        ssize_t n;
        do {
            n = read(STDIN_FILENO, in_buf, sizeof(in_buf));
        } while (n < 0 && errno == EINTR);
        if (n < 0) return -2;
        if (n == 0) return -1;
        in_pos = 0;
        in_len = (size_t)n;
    }
    return (unsigned char)in_buf[in_pos++];
}

static inline ssize_t read_line(char *line, size_t cap, int *trunc) {
    size_t len = 0;
    int got = 0;
    *trunc = 0;
    for (;;) {
        int c = in_getc();
        if (c == -2) return -2;
        if (c == -1) return got ? (line[len] = '\0', (ssize_t)len) : -1;
        got = 1;
        if (c == '\n') break;
        if (c == '\r') continue;
        if (len + 1 < cap) line[len++] = (char)c;
        else *trunc = 1;
    }
    line[len] = '\0';
    return (ssize_t)len;
}

static inline int next_int(const char **p, int *out) {
    const char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '\0') { *p = s; return PARSE_END; }

    int neg = 0;
    if (*s == '-' || *s == '+') neg = (*s++ == '-');
    if (*s < '0' || *s > '9') return PARSE_BAD;

    unsigned long long limit = neg ? 2147483648ULL : 2147483647ULL;
    unsigned long long v = 0;
    int overflow = 0;
    while (*s >= '0' && *s <= '9') {
        unsigned long long d = (unsigned long long)(*s++ - '0');
        if (v > (limit - d) / 10ULL) overflow = 1;
        else v = v * 10ULL + d;
    }
    if (*s != '\0' && *s != ' ' && *s != '\t') return PARSE_BAD;
    if (overflow) return PARSE_RANGE;

    *p = s;
    *out = neg ? (v == 2147483648ULL ? (-2147483647 - 1) : -(int)v) : (int)v;
    return PARSE_OK;
}

static inline int parse_args(const char *p, int *args, int count) {
    for (int i = 0; i < count; i++) {
        int r = next_int(&p, &args[i]);
        if (r == PARSE_END)   { out_str(STDERR_FILENO, "error: not enough arguments\n"); return -1; }
        if (r == PARSE_BAD)   { out_str(STDERR_FILENO, "error: argument is not an integer\n"); return -1; }
        if (r == PARSE_RANGE) { out_str(STDERR_FILENO, "error: argument is out of int range\n"); return -1; }
    }
    int extra;
    if (next_int(&p, &extra) != PARSE_END) {
        out_str(STDERR_FILENO, "error: too many arguments\n");
        return -1;
    }
    return 0;
}

static inline int run_repl(prime_count_fn *f_prime, pi_fn *f_pi,
                           int (*on_switch)(void *), void *ctx) {
    char line[1024];
    for (;;) {
        int trunc;
        ssize_t len = read_line(line, sizeof(line), &trunc);
        if (len == -1) return 0;
        if (len == -2) { out_str(STDERR_FILENO, "error: read failed\n"); return 1; }
        if (trunc)     { out_str(STDERR_FILENO, "error: line is too long\n"); continue; }

        const char *p = line;
        int cmd, a[2];
        int r = next_int(&p, &cmd);
        if (r == PARSE_END) continue;
        if (r != PARSE_OK)  { out_str(STDERR_FILENO, "error: invalid command\n"); continue; }

        if (cmd == 0) {
            if (parse_args(p, a, 0) != 0) continue;
            if (!on_switch) out_str(STDOUT_FILENO, "switching is not supported in this program\n");
            else on_switch(ctx);
        } else if (cmd == 1) {
            if (parse_args(p, a, 2) != 0) continue;
            if (a[0] < 1 || a[1] < 1) { out_str(STDERR_FILENO, "error: a and b must be natural numbers\n"); continue; }
            if (a[0] > a[1])          { out_str(STDERR_FILENO, "error: a must not be greater than b\n"); continue; }
            int res = (*f_prime)(a[0], a[1]);
            if (res < 0) { out_str(STDERR_FILENO, "error: not enough memory\n"); continue; }
            out_str(STDOUT_FILENO, "prime_count("); out_int(STDOUT_FILENO, a[0]);
            out_str(STDOUT_FILENO, ", ");           out_int(STDOUT_FILENO, a[1]);
            out_str(STDOUT_FILENO, ") = ");         out_int(STDOUT_FILENO, res);
            out_str(STDOUT_FILENO, "\n");
        } else if (cmd == 2) {
            if (parse_args(p, a, 1) != 0) continue;
            if (a[0] < 1) { out_str(STDERR_FILENO, "error: k must be a natural number\n"); continue; }
            float res = (*f_pi)(a[0]);
            out_str(STDOUT_FILENO, "pi(");  out_int(STDOUT_FILENO, a[0]);
            out_str(STDOUT_FILENO, ") = "); out_float(STDOUT_FILENO, res);
            out_str(STDOUT_FILENO, "\n");
        } else {
            out_str(STDERR_FILENO, "error: unknown command\n");
        }
    }
}

#endif