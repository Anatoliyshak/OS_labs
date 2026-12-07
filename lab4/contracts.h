#ifndef CONTRACTS_H
#define CONTRACTS_H

int prime_count(int a, int b);
float pi(int k);

typedef int (*prime_count_fn)(int a, int b);
typedef float (*pi_fn)(int k);

#endif
