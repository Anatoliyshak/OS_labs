#include "contracts.h"

int prime_count(int a, int b) {
    if (a < 2) a = 2;
    int count = 0;
    for (long long n = a; n <= (long long)b; n++) {
        int is_prime = 1;
        for (long long d = 2; d < n; d++) {
            if (n % d == 0) {
                is_prime = 0;
                break;
            }
        }
        count += is_prime;
    }
    return count;
}

float pi(int k) {
    if (k <= 0) return 0.0f;
    double sum = 0.0;
    for (int n = 0; n < k; n++) {
        double term = 1.0 / (2.0 * (double)n + 1.0);
        sum += (n & 1) ? -term : term;
    }
    return (float)(4.0 * sum);
}