#define _DEFAULT_SOURCE

#include <stddef.h>
#include <sys/mman.h>
#include "contracts.h"

int prime_count(int a, int b) {
    if (b < 2) return 0;
    if (a < 2) a = 2;
    if (a > b) return 0;

    size_t last = (size_t)b;
    size_t size = last + 1U;
    unsigned char *comp = mmap(NULL, size, PROT_READ | PROT_WRITE,
                               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (comp == MAP_FAILED) return -1;

    for (size_t i = 2; i * i <= last; i++) {
        if (comp[i]) continue;
        for (size_t j = i * i; j <= last; j += i) {
            comp[j] = 1;
        }
    }

    int count = 0;
    for (size_t n = (size_t)a; n <= last; n++) {
        if (!comp[n]) count++;
    }

    munmap(comp, size);
    return count;
}

float pi(int k) {
    if (k <= 0) return 0.0f;
    double prod = 1.0;
    for (int n = 1; n <= k; n++) {
        double two_n = 2.0 * (double)n;
        prod *= (two_n / (two_n - 1.0)) * (two_n / (two_n + 1.0));
    }
    return (float)(2.0 * prod);
}