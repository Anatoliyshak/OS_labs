#define _DEFAULT_SOURCE

#include "common.h"

int main(void) {
    prime_count_fn f_prime = prime_count;
    pi_fn f_pi = pi;
    return run_repl(&f_prime, &f_pi, NULL, NULL);
}