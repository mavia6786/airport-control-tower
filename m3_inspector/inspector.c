#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

#define FIFO_LEGDONE "/tmp/atc_legdone"
#define FIFO_RETRY   "/tmp/atc_retry"
#define FIFO_CLEARED "/tmp/atc_cleared"
#define MAXF 16
#define MAXL 64
#define QN 256

struct job { char flight[32]; int leg, nlegs; char path[256], want[128]; };
struct fl {
    char name[32]; int nlegs, used;
    int ok[MAXL + 1], known[MAXL + 1];
    char path[MAXL + 1][256], want[MAXL + 1][128];
};

static struct fl flights[MAXF];
static pthread_mutex_t tab_lock = PTHREAD_MUTEX_INITIALIZER;
static struct job queue[QN];
static int qhead = 0, qtail = 0;
static pthread_mutex_t q_lock = PTHREAD_MUTEX_INITIALIZER;
static sem_t jobs, space, verified, merger_exit;
static volatile sig_atomic_t stop = 0, recheck = 0;

static void on_int(int s) { (void)s; stop = 1; }
static void on_usr1(int s) { (void)s; recheck = 1; }

/* run sha256sum in a child, read the hash text from a pipe */
static int hash_file(const char *path, char out[65]) {
    int fd[2];
    if (pipe2(fd, O_CLOEXEC) < 0) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        dup2(fd[1], STDOUT_FILENO);
        execlp("sha256sum", "sha256sum", path, (char *)NULL);
        _exit(127);
    }
    close(fd[1]);
    char buf[256] = {0};
    ssize_t n = read(fd[0], buf, sizeof buf - 1);
    close(fd[0]);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR);
    if (n < 64) return -1;
    memcpy(out, buf, 64); out[64]  = 0;
    return 0;
}

static void send_fifo(const char *fifo, const char *msg) {
    int fd = open(fifo, O_WRONLY | O_NONBLOCK);
    if (fd < 0) { printf("[inspector] no reader on %s, skipped: %s", fifo, msg); return; }
    if (write(fd, msg, strlen(msg)) < 0) perror("write");
    close(fd);
}

/* caller must hold tab_lock */
static struct fl *get_flight(const char *name, int nlegs) {
    for (int i = 0; i < MAXF; i++)
        if (flights[i].used && strcmp(flights[i].name, name) == 0) return &flights[i];
    for (int i = 0; i < MAXF; i++)
        if (!flights[i].used) {
            memset(&flights[i], 0, sizeof flights[i]);
            flights[i].used = 1;
            snprintf(flights[i].name, sizeof flights[i].name, "%s", name);
            flights[i].nlegs = nlegs;
            return &flights[i];
        }
    return NULL;
}

static int submit(const struct job *j) {
    if (sem_trywait(&space) < 0) { printf("[inspector] queue full, dropped %s\n", j->flight); return -1; }
    pthread_mutex_lock(&q_lock);
    queue[qtail] = *j; qtail = (qtail + 1) % QN;
    pthread_mutex_unlock(&q_lock);
    sem_post(&jobs);
    return 0;
}

static void pop_job(struct job *j) {
    pthread_mutex_lock(&q_lock);
    *j = queue[qhead]; qhead = (qhead + 1) % QN;
    pthread_mutex_unlock(&q_lock);
    sem_post(&space);
}
/* caller must hold tab_lock */
/* ---- merge buffer pool: fixed frames, mutex, FIFO / LRU replacement ---- */
#include <stdlib.h>
#include <string.h>
#define POOL_PG  4096
#define POOL_MAX 16
struct frame { int valid, leg, blk, len; char flight[32]; long stamp; char data[POOL_PG]; };
static struct frame pool[POOL_MAX];
static int pool_n = 4, pool_lru = 1;
static long pool_tick = 0, pool_faults = 0, pool_hits = 0;
static pthread_mutex_t pool_lock = PTHREAD_MUTEX_INITIALIZER;

/* copy block blk of leg into buf via the pool; returns bytes, 0 at EOF */
static int pool_read(FILE *src, const char *flight, int leg, int blk, char *buf) {
    pthread_mutex_lock(&pool_lock);
    pool_tick++;
    for (int i = 0; i < pool_n; i++) {
        struct frame *fr = &pool[i];
        if (fr->valid && fr->leg == leg && fr->blk == blk && !strcmp(fr->flight, flight)) {
            pool_hits++;
            if (pool_lru) fr->stamp = pool_tick;
            int len = fr->len;
            memcpy(buf, fr->data, len);
            pthread_mutex_unlock(&pool_lock);
            return len;
        }
    }
    pool_faults++;
    int v = -1;
    for (int i = 0; i < pool_n; i++) if (!pool[i].valid) { v = i; break; }
    if (v < 0) { v = 0; for (int i = 1; i < pool_n; i++) if (pool[i].stamp < pool[v].stamp) v = i; }
    struct frame *fr = &pool[v];
    fseek(src, (long)blk * POOL_PG, SEEK_SET);
    int len = (int)fread(fr->data, 1, POOL_PG, src);
    if (len <= 0) { pool_faults--; fr->valid = 0; pthread_mutex_unlock(&pool_lock); return 0; }
    fr->valid = 1; fr->leg = leg; fr->blk = blk; fr->len = len; fr->stamp = pool_tick;
    snprintf(fr->flight, sizeof fr->flight, "%s", flight);
    memcpy(buf, fr->data, len);
    pthread_mutex_unlock(&pool_lock);
    return len;
}

static void pool_report(void) {
    pthread_mutex_lock(&pool_lock);
    printf("[inspector] pool %s %d frames: faults %ld hits %ld\n",
           pool_lru ? "LRU" : "FIFO", pool_n, pool_faults, pool_hits);
    pthread_mutex_unlock(&pool_lock);
}

/* Divert: drop a flight's temp legs and partial record, reject it */
static void divert_flight(const char *name) {
    char rec[300], msg[64];
    int found = 0;
    pthread_mutex_lock(&tab_lock);
    for (int i = 0; i < MAXF; i++) {
        struct fl *f = &flights[i];
        if (!f->used || strcmp(f->name, name)) continue;
        for (int l = 1; l <= f->nlegs; l++)
            if (f->path[l][0]) unlink(f->path[l]);
        f->used = 0;
        found = 1;
        break;
    }
    pthread_mutex_unlock(&tab_lock);
    snprintf(rec, sizeof rec, "/tmp/atc_%s_record.log", name);
    unlink(rec);
    printf("[inspector] %s DIVERTED: %s, temp legs and partial record deleted\n",
           name, found ? "removed from table" : "not in table");
    fflush(stdout);
    snprintf(msg, sizeof msg, "%s REJECTED\n", name);
    send_fifo(FIFO_CLEARED, msg);
}

static void merge_flight(struct fl *f) {
    char outp[300];
    snprintf(outp, sizeof outp, "/tmp/atc_%s_record.log", f->name);
    FILE *out = fopen(outp, "w");
    if (!out) { perror("fopen"); return; }
    for (int i = 1; i <= f->nlegs; i++) {
        FILE *src = fopen(f->path[i], "r");
        if (!src) continue;
        char buf[POOL_PG];
        int n;
        for (int blk = 0; (n = pool_read(src, f->name, i, blk, buf)) > 0; blk++) fwrite(buf, 1, n, out);
        fclose(src);
        unlink(f->path[i]);
    }
    fclose(out);
    char h[65] = "?";
    hash_file(outp, h);
    printf("[inspector] %s merged -> %s\n[inspector] final hash %s\n", f->name, outp, h);
    pool_report();
    fflush(stdout);
    char msg[64];
    snprintf(msg, sizeof msg, "%s CLEARED\n", f->name);
    send_fifo(FIFO_CLEARED, msg);
    f->used = 0;
}
/* inspector worker: check one leg with a sha256sum child */
static void *worker(void *arg) {
    (void)arg;
    for (;;) {
        sem_wait(&jobs);
        if (stop) break;
        struct job j;
        pop_job(&j);
        char got[65];
        int good = (hash_file(j.path, got) == 0 && strcmp(got, j.want) == 0);
        pthread_mutex_lock(&tab_lock);
        struct fl *f = get_flight(j.flight, j.nlegs);
        if (f) {
            f->known[j.leg] = 1;
            snprintf(f->path[j.leg], sizeof f->path[j.leg], "%s", j.path);
            snprintf(f->want[j.leg], sizeof f->want[j.leg], "%s", j.want);
            f->ok[j.leg] = good;
        }
        printf("[inspector] %s leg %d/%d %s %s\n", j.flight, j.leg, j.nlegs, good ? "OK" : "BAD", j.path);
        fflush(stdout);
        pthread_mutex_unlock(&tab_lock);
        if (good) sem_post(&verified);
        else {
            char msg[64];
            snprintf(msg, sizeof msg, "%s %d\n", j.flight, j.leg - 1);
            send_fifo(FIFO_RETRY, msg);
        }
    }
    return NULL;
}

/* detached merger: wakes when a leg is verified, merges finished flights */
/* final merge runs with SIGINT / SIGUSR1 blocked (sigprocmask) */
static void merge_flight_safe(struct fl *f) {
    sigset_t bs, bo;
    sigemptyset(&bs);
    sigaddset(&bs, SIGINT);
    sigaddset(&bs, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &bs, &bo);
    merge_flight(f);
    pthread_sigmask(SIG_SETMASK, &bo, NULL);
}

static void *merger(void *arg) {
    (void)arg;
    sigset_t blk, old;
    sigemptyset(&blk);
    sigaddset(&blk, SIGINT);
    sigaddset(&blk, SIGUSR1);
    for (;;) {
        sem_wait(&verified);
        if (stop) break;
        pthread_sigmask(SIG_BLOCK, &blk, &old);
        pthread_mutex_lock(&tab_lock);
        for (int i = 0; i < MAXF; i++) {
            struct fl *f = &flights[i];
            if (!f->used) continue;
            int all = 1;
            for (int k = 1; k <= f->nlegs; k++) if (!f->ok[k]) all = 0;
            if (all) merge_flight_safe(f);
        }
        pthread_mutex_unlock(&tab_lock);
        pthread_sigmask(SIG_SETMASK, &old, NULL);
    }
    sem_post(&merger_exit);
    return NULL;
}/* SIGUSR1 = "Inspect now": re-queue every unmerged leg */
static void do_recheck(void) {
    printf("[inspector] SIGUSR1: rechecking all unmerged legs\n");
    fflush(stdout);
    pthread_mutex_lock(&tab_lock);
    for (int i = 0; i < MAXF; i++) {
        struct fl *f = &flights[i];
        if (!f->used) continue;
        for (int k = 1; k <= f->nlegs; k++) {
            if (!f->known[k]) continue;
            struct job j;
            snprintf(j.flight, sizeof j.flight, "%s", f->name);
            j.leg = k;
            j.nlegs = f->nlegs;
            snprintf(j.path, sizeof j.path, "%s", f->path[k]);
            snprintf(j.want, sizeof j.want, "%s", f->want[k]);
            submit(&j);
        }
    }
    pthread_mutex_unlock(&tab_lock);
}
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--policy") && i + 1 < argc) pool_lru = strcmp(argv[++i], "fifo") != 0;
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) {
            int v = atoi(argv[++i]);
            if (v >= 1 && v <= POOL_MAX) pool_n = v;
        }
    }
    printf("[inspector] buffer pool: %d frames, %s\n", pool_n, pool_lru ? "LRU" : "FIFO");
    /* block signals first so the threads inherit the block: only main handles them */
    sigset_t blk, old;
    sigemptyset(&blk);
    sigaddset(&blk, SIGINT);
    sigaddset(&blk, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &blk, &old);

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_int;
    sigaction(SIGINT, &sa, NULL);
    sa.sa_handler = on_usr1;
    sigaction(SIGUSR1, &sa, NULL);

    sem_init(&jobs, 0, 0);
    sem_init(&space, 0, QN);
    sem_init(&verified, 0, 0);
    sem_init(&merger_exit, 0, 0);

    pthread_t w[2], m;
    for (int i = 0; i < 2; i++) pthread_create(&w[i], NULL, worker, NULL);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_create(&m, &at, merger, NULL);

    pthread_sigmask(SIG_SETMASK, &old, NULL);

    if (mkfifo(FIFO_LEGDONE, 0666) < 0 && errno != EEXIST) { perror("mkfifo"); return 1; }
    int fd = open(FIFO_LEGDONE, O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    FILE *in = fdopen(fd, "r");
    printf("inspector pid %d | Ctrl+C = stop | kill -USR1 %d = inspect now\n", getpid(), getpid());
    fflush(stdout);

    char line[512];
    while (!stop) {
        if (recheck) { recheck = 0; do_recheck(); }
        if (!fgets(line, sizeof line, in)) {
            if (errno == EINTR) { clearerr(in); continue; }
            break;
        }
        char dn[32], dk[16];
        if (sscanf(line, "%31s %15s", dn, dk) == 2 && !strcmp(dk, "DIVERT")) {
            divert_flight(dn);
            continue;
        }
        struct job j;
        if (sscanf(line, "%31s %d %255s %127s %d",
                   j.flight, &j.leg, j.path, j.want, &j.nlegs) != 5) {
            printf("[inspector] bad line: %s", line);
            continue;
        }
        if (j.nlegs < 1 || j.nlegs > MAXL ||
            j.leg < 0 || j.leg >= j.nlegs) {
            printf("[inspector] bad leg numbers: %s", line);
            continue;
        }
        j.leg++;
        submit(&j);
    }


    printf("\ninspector shutting down\n");
    stop = 1;
    sem_post(&jobs);
    sem_post(&jobs);
    sem_post(&verified);
    for (int i = 0; i < 2; i++) pthread_join(w[i], NULL);
    while (sem_wait(&merger_exit) < 0 && errno == EINTR);
    fclose(in);
    unlink(FIFO_LEGDONE);
    return 0;
}
