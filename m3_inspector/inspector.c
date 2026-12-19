#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

#define FIFO_LEGDONE "/tmp/atc_legdone"
#define FIFO_RETRY   "/tmp/atc_retry"
#define FIFO_CLEARED "/tmp/atc_cleared"

static volatile sig_atomic_t stop = 0;
static void on_int(int s) { (void)s; stop = 1; }

/* run sha256sum in a child, read the hash text from a pipe */
static int hash_file(const char *path, char out[65]) {
    int fd[2];
    if (pipe(fd) < 0) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        dup2(fd[1], STDOUT_FILENO);
        close(fd[0]); close(fd[1]);
        execlp("sha256sum", "sha256sum", path, (char *)NULL);
        _exit(127);}
    close(fd[1]);
    char buf[256] = {0};
    ssize_t n = read(fd[0], buf, sizeof buf - 1);
    close(fd[0]);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR);
    if (n < 64) return -1;
    memcpy(out, buf, 64); out[64] = 0;
    return 0;
}

#define MAXF 16
#define MAXL 64
struct fl { char name[32]; int nlegs; int ok[MAXL + 1]; char path[MAXL + 1][256]; int used; };
static struct fl flights[MAXF];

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

static void send_fifo(const char *fifo, const char *msg) {
    int fd = open(fifo, O_WRONLY | O_NONBLOCK);
    if (fd < 0) { printf("[inspector] no reader on %s, skipped: %s", fifo, msg); return; }
    if (write(fd, msg, strlen(msg)) < 0) perror("write");
    close(fd);
}

static void merge_flight(struct fl *f) {
    char outp[300];
    snprintf(outp, sizeof outp, "/tmp/atc_%s_record.log", f->name);
    FILE *out = fopen(outp, "w");
    if (!out) { perror("fopen"); return; }
    for (int i = 1; i <= f->nlegs; i++) {
        FILE *src = fopen(f->path[i], "r");
        if (!src) continue;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, src)) > 0) fwrite(buf, 1, n, out);
        fclose(src);
        unlink(f->path[i]);
    }
    fclose(out);
    char h[65] = "?";
    hash_file(outp, h);
    printf("[inspector] %s merged -> %s\n[inspector] final hash %s\n", f->name, outp, h);
    char msg[64];
    snprintf(msg, sizeof msg, "%s CLEARED\n", f->name);
    send_fifo(FIFO_CLEARED, msg);
    f->used = 0;
}

int main(void) {
    struct sigaction sa = {0};
    sa.sa_handler = on_int;
    sigaction(SIGINT, &sa, NULL);

    if (mkfifo(FIFO_LEGDONE, 0666) < 0 && errno != EEXIST) { perror("mkfifo"); return 1; }
    int fd = open(FIFO_LEGDONE, O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    FILE *in = fdopen(fd, "r");
    printf("inspector ready, waiting on %s (Ctrl+C = stop)\n", FIFO_LEGDONE);

    char line[512];
    while (!stop && fgets(line, sizeof line, in)) {
        char flight[32], path[256], want[128];
        int leg, nlegs;
        if (sscanf(line, "%31s %d %d %255s %127s", flight, &leg, &nlegs, path, want) != 5) {
            printf("[inspector] bad line: %s", line);
            continue;
        }
        if (nlegs < 1 || nlegs > MAXL || leg < 1 || leg > nlegs) {
            printf("[inspector] bad leg numbers: %s", line);
            continue;
        }
        struct fl *f = get_flight(flight, nlegs);
        if (!f) { printf("[inspector] too many flights, dropped %s\n", flight); continue; }
        char got[65];
        if (hash_file(path, got) == 0 && strcmp(got, want) == 0) {
            printf("[inspector] %s leg %d/%d OK\n", flight, leg, nlegs);
            f->ok[leg] = 1;
            snprintf(f->path[leg], sizeof f->path[leg], "%s", path);
            int all = 1;
            for (int i = 1; i <= f->nlegs; i++) if (!f->ok[i]) all =0;
            if (all) merge_flight(f);
        } else {
            printf("[inspector] %s leg %d/%d BAD\n", flight, leg, nlegs);
            char msg[64];
            snprintf(msg, sizeof msg, "%s %d\n", flight, leg);
            send_fifo(FIFO_RETRY, msg);
        }
        fflush(stdout);
    }
    printf("\ninspector shutting down\n");
    fclose(in);
    unlink(FIFO_LEGDONE);
    return 0;
}
