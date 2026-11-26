#define _POSIX_C_SOURCE 200809L

#include <stddef.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <semaphore.h>

#define SHM_SIZE      4096U
#define SHM_DATA_SIZE (SHM_SIZE - sizeof(uint32_t))
#define NAME_MAX_LEN  64U
#define ERR(lit) err_msg((lit), sizeof(lit) - 1)

typedef struct {
    uint32_t length;
    char data[SHM_DATA_SIZE];
} ShmBuf;

typedef struct {
    char shm_name[NAME_MAX_LEN];
    char sem_empty_name[NAME_MAX_LEN];
    char sem_full_name[NAME_MAX_LEN];
    int shm_fd;
    ShmBuf *shm;
    sem_t *sem_empty;
    sem_t *sem_full;
} Channel;

static void err_msg(const char *s, size_t len) {
    if (write(STDERR_FILENO, s, len) < 0) {}
}

static int sem_wait_retry(sem_t *sem) {
    while (sem_wait(sem) == -1) {
        if (errno != EINTR) return -1;
    }
    return 0;
}

static void build_name(char *dst, const char *prefix, pid_t pid, int id) {
    size_t pos = 0;
    while (prefix[pos] != '\0') {
        dst[pos] = prefix[pos];
        pos++;
    }

    char digits[20];
    size_t d = 0;
    unsigned long long p = (unsigned long long)pid;
    if (p == 0) digits[d++] = '0';
    while (p > 0) {
        digits[d++] = (char)('0' + (p % 10ULL));
        p /= 10ULL;
    }
    while (d > 0) dst[pos++] = digits[--d];

    dst[pos++] = '_';
    dst[pos++] = (char)('0' + id);
    dst[pos] = '\0';
}

static int create_channel(Channel *ch, pid_t pid, int id) {
    build_name(ch->shm_name, "/lab3_shm_", pid, id);
    build_name(ch->sem_empty_name, "/lab3_empty_", pid, id);
    build_name(ch->sem_full_name, "/lab3_full_", pid, id);

    ch->shm_fd = shm_open(ch->shm_name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (ch->shm_fd < 0) {
        ERR("shm_open error\n");
        return -1;
    }

    if (ftruncate(ch->shm_fd, (off_t)SHM_SIZE) < 0) {
        close(ch->shm_fd);
        shm_unlink(ch->shm_name);
        ERR("ftruncate error\n");
        return -1;
    }

    void *mapped = mmap(NULL, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, ch->shm_fd, 0);
    if (mapped == MAP_FAILED) {
        close(ch->shm_fd);
        shm_unlink(ch->shm_name);
        ERR("mmap error\n");
        return -1;
    }
    ch->shm = (ShmBuf *)mapped;

    ch->sem_empty = sem_open(ch->sem_empty_name, O_CREAT | O_EXCL, 0600, 1);
    if (ch->sem_empty == SEM_FAILED) {
        munmap(ch->shm, SHM_SIZE);
        close(ch->shm_fd);
        shm_unlink(ch->shm_name);
        ERR("sem_open error\n");
        return -1;
    }

    ch->sem_full = sem_open(ch->sem_full_name, O_CREAT | O_EXCL, 0600, 0);
    if (ch->sem_full == SEM_FAILED) {
        sem_close(ch->sem_empty);
        sem_unlink(ch->sem_empty_name);
        munmap(ch->shm, SHM_SIZE);
        close(ch->shm_fd);
        shm_unlink(ch->shm_name);
        ERR("sem_open error\n");
        return -1;
    }

    return 0;
}

static void destroy_channel(Channel *ch) {
    munmap(ch->shm, SHM_SIZE);
    close(ch->shm_fd);
    shm_unlink(ch->shm_name);
    sem_close(ch->sem_empty);
    sem_close(ch->sem_full);
    sem_unlink(ch->sem_empty_name);
    sem_unlink(ch->sem_full_name);
}

static int shm_send(Channel *ch, const char *buf, size_t len) {
    for (size_t off = 0; off < len; ) {
        size_t part = len - off;
        if (part > SHM_DATA_SIZE) part = SHM_DATA_SIZE;

        if (sem_wait_retry(ch->sem_empty) < 0) {
            ERR("sem_wait error\n");
            return -1;
        }
        ch->shm->length = (uint32_t)part;
        for (size_t k = 0; k < part; k++) {
            ch->shm->data[k] = buf[off + k];
        }
        if (sem_post(ch->sem_full) < 0) {
            ERR("sem_post error\n");
            return -1;
        }
        off += part;
    }
    return 0;
}

static int shm_send_eof(Channel *ch) {
    if (sem_wait_retry(ch->sem_empty) < 0) {
        ERR("sem_wait error\n");
        return -1;
    }
    ch->shm->length = UINT32_MAX;
    if (sem_post(ch->sem_full) < 0) {
        ERR("sem_post error\n");
        return -1;
    }
    return 0;
}

static int read_filename(char *buf, size_t max_len) {
    size_t idx = 0;
    char c;
    ssize_t n;
    while ((n = read(STDIN_FILENO, &c, 1)) > 0) {
        if (c == '\n') break;
        if (c == '\r') continue;
        if (idx >= max_len - 1) return -1;
        buf[idx++] = c;
    }
    if (n <= 0 || idx == 0) return -1;
    buf[idx] = '\0';
    return 0;
}

static pid_t spawn_child(const Channel *ch, int out_fd, int f1, int f2, int sfd1, int sfd2) {
    pid_t pid = fork();
    if (pid == 0) {
        if (dup2(out_fd, STDOUT_FILENO) < 0) {
            ERR("dup2 error\n");
            _exit(1);
        }
        close(f1);
        close(f2);
        close(sfd1);
        close(sfd2);

        execl("./child", "child", ch->shm_name, ch->sem_empty_name, ch->sem_full_name, (char *)NULL);
        ERR("exec error\n");
        _exit(1);
    }
    return pid;
}

int main(void) {
    char file1[256], file2[256];
    if (read_filename(file1, sizeof(file1)) < 0 ||
        read_filename(file2, sizeof(file2)) < 0) {
        ERR("file's name error\n");
        return 1;
    }

    int file1_fd = open(file1, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (file1_fd < 0) {
        ERR("file error\n");
        return 1;
    }
    int file2_fd = open(file2, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (file2_fd < 0) {
        close(file1_fd);
        ERR("file error\n");
        return 1;
    }

    pid_t self_pid = getpid();
    Channel ch1, ch2;
    if (create_channel(&ch1, self_pid, 1) < 0) {
        close(file1_fd);
        close(file2_fd);
        return 1;
    }
    if (create_channel(&ch2, self_pid, 2) < 0) {
        destroy_channel(&ch1);
        close(file1_fd);
        close(file2_fd);
        return 1;
    }

    pid_t pid1 = spawn_child(&ch1, file1_fd, file1_fd, file2_fd, ch1.shm_fd, ch2.shm_fd);
    pid_t pid2 = (pid1 > 0) ? spawn_child(&ch2, file2_fd, file1_fd, file2_fd, ch1.shm_fd, ch2.shm_fd) : -1;

    close(file1_fd);
    close(file2_fd);

    if (pid1 < 0 || pid2 < 0) {
        ERR("fork error\n");
        if (pid1 > 0) {
            shm_send_eof(&ch1);
            waitpid(pid1, NULL, 0);
        }
        destroy_channel(&ch1);
        destroy_channel(&ch2);
        return 1;
    }

    char buf[4096], short_buf[11];
    size_t len = 0;
    ssize_t bytes;
    int io_err = 0;

    while (!io_err && (bytes = read(STDIN_FILENO, buf, sizeof(buf))) > 0) {
        for (ssize_t i = 0; i < bytes; i++) {
            if (buf[i] == '\n') {
                if (len <= 10) {
                    short_buf[len] = '\n';
                    if (shm_send(&ch1, short_buf, len + 1) < 0) { io_err = 1; break; }
                } else if (shm_send(&ch2, "\n", 1) < 0) {
                    io_err = 1;
                    break;
                }
                len = 0;
            } else if (len < 10) {
                short_buf[len++] = buf[i];
            } else {
                if (len == 10 && shm_send(&ch2, short_buf, 10) < 0) { io_err = 1; break; }
                len = 11;
                ssize_t start = i;
                while (i < bytes && buf[i] != '\n') i++;
                size_t chunk = (size_t)(i - start + (i < bytes));
                if (shm_send(&ch2, buf + start, chunk) < 0) { io_err = 1; break; }
                if (i < bytes) len = 0;
            }
        }
    }

    if (!io_err && bytes < 0) {
        ERR("input error\n");
        io_err = 1;
    }
    if (!io_err && len > 0 && len <= 10 && shm_send(&ch1, short_buf, len) < 0) {
        io_err = 1;
    }

    if (shm_send_eof(&ch1) < 0) io_err = 1;
    if (shm_send_eof(&ch2) < 0) io_err = 1;

    int st1 = 0, st2 = 0;
    int wait_err = (waitpid(pid1, &st1, 0) < 0 || waitpid(pid2, &st2, 0) < 0 ||
                    !WIFEXITED(st1) || WEXITSTATUS(st1) != 0 ||
                    !WIFEXITED(st2) || WEXITSTATUS(st2) != 0);

    destroy_channel(&ch1);
    destroy_channel(&ch2);

    if (io_err || wait_err) {
        if (wait_err) ERR("child/wait error\n");
        return 1;
    }
    return 0;
}
