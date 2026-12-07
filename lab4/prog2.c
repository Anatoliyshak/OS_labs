#define _DEFAULT_SOURCE

#include <dlfcn.h>
#include "common.h"

typedef struct {
    const char *paths[2];
    int cur;
    void *handle;
    prime_count_fn f_prime;
    pi_fn f_pi;
} LibCtx;

static void print_dl_err(const char *what, const char *path) {
    const char *msg = dlerror();
    out_str(STDERR_FILENO, "error: ");
    out_str(STDERR_FILENO, what);
    out_str(STDERR_FILENO, " ");
    out_str(STDERR_FILENO, path);
    if (msg) {
        out_str(STDERR_FILENO, ": ");
        out_str(STDERR_FILENO, msg);
    }
    out_str(STDERR_FILENO, "\n");
}

static int load_impl(LibCtx *ctx, int idx) {
    const char *path = ctx->paths[idx];
    void *h = dlopen(path, RTLD_LOCAL | RTLD_NOW);
    if (!h) {
        print_dl_err("cannot load", path);
        return -1;
    }

    union { void *p; prime_count_fn f; } u1 = { dlsym(h, "prime_count") };
    if (!u1.p) {
        print_dl_err("cannot find prime_count in", path);
        dlclose(h);
        return -1;
    }

    union { void *p; pi_fn f; } u2 = { dlsym(h, "pi") };
    if (!u2.p) {
        print_dl_err("cannot find pi in", path);
        dlclose(h);
        return -1;
    }

    if (ctx->handle) dlclose(ctx->handle);
    ctx->handle = h;
    ctx->f_prime = u1.f;
    ctx->f_pi = u2.f;
    ctx->cur = idx;

    out_str(STDOUT_FILENO, "implementation ");
    out_int(STDOUT_FILENO, idx + 1);
    out_str(STDOUT_FILENO, " (");
    out_str(STDOUT_FILENO, path);
    out_str(STDOUT_FILENO, ")\n");
    return 0;
}

static int on_switch(void *arg) {
    LibCtx *ctx = (LibCtx *)arg;
    return load_impl(ctx, 1 - ctx->cur);
}

int main(int argc, char **argv) {
    LibCtx ctx = { {"./libimpl1.so", "./libimpl2.so"}, 0, NULL, NULL, NULL };

    if (argc == 3) {
        ctx.paths[0] = argv[1];
        ctx.paths[1] = argv[2];
    } else if (argc != 1) {
        out_str(STDERR_FILENO, "usage: prog2 [<lib1> <lib2>]\n");
        return 1;
    }

    if (load_impl(&ctx, 0) != 0) return 1;

    int status = run_repl(&ctx.f_prime, &ctx.f_pi, on_switch, &ctx);
    if (ctx.handle) dlclose(ctx.handle);
    return status;
}