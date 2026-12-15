#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define NFLIGHTS 3
#define FIFO_LANDED "/tmp/atc_landed"

static const char *ids[NFLIGHTS]   = {"FL101", "FL202", "FL303"};
static const char *types[NFLIGHTS] = {"ARRIVAL", "DEPARTURE", "ARRIVAL"};
static pid_t pids[NFLIGHTS];
static volatile sig_atomic_t done[NFLIGHTS];
static volatile sig_atomic_t reaped = 0;
static volatile sig_atomic_t stop = 0;
static volatile int started = 0;
static int fifo_fd;
static int pipefd[2];
static FILE *in;

/* ---------- signal handlers (sirf main thread mein chalte hain) ---------- */
static void on_sigchld(int sig) {
    (void)sig;
    int saved = errno;
    int st;
    pid_t p;
    while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
        for (int i = 0; i < NFLIGHTS; i++)
            if (pids[i] == p) done[i] = 1;
        reaped++;
    }
    errno = saved;
}

static void on_sigint(int sig) {
    (void)sig;
    stop = 1;
}

/* baaki threads signals block rakhein, taake signal main thread ko mile */
static void block_signals(void) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGINT);
    sigaddset(&s, SIGCHLD);
    pthread_sigmask(SIG_BLOCK, &s, NULL);
}

/* ---------- M4: watcher thread (detached), har flight ke liye ek ---------- */
static void *watcher(void *arg) {
    int i = *(int *)arg;
    block_signals();
    while (!done[i] && !stop) {
        usleep(700000);
        if (!done[i])
            printf("[watcher] %s still in progress\n", ids[i]);
    }
    printf("[watcher] %s finished\n", ids[i]);
    return NULL;
}

/* ---------- M4: reader thread, pipe se status padhta hai ---------- */
static void *reader(void *arg) {
    (void)arg;
    block_signals();
    char buf[256];
    while (fgets(buf, sizeof buf, in) != NULL) {
        printf("[reader] got: %s", buf);

        char id[32], type[32], state[32];
        if (sscanf(buf, "%31s %31s %31s", id, type, state) == 3 &&
            strcmp(type, "ARRIVAL") == 0 && strcmp(state, "CLEARED") == 0) {
            char msg[80];
            int n = snprintf(msg, sizeof msg, "%s LANDED\n", id);
            if (write(fifo_fd, msg, n) < 0)
                perror("write fifo");
        }
    }
    return NULL;
}

/* ---------- M4: dispatcher thread, flights start karta hai ---------- */
static void *dispatcher(void *arg) {
    (void)arg;
    static int idx[NFLIGHTS];
    block_signals();

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    for (int i = 0; i < NFLIGHTS && !stop; i++) {
        pids[i] = fork();
        if (pids[i] < 0) { perror("fork"); break; }
        if (pids[i] == 0) {                 /* child */
            sigset_t none;
            sigemptyset(&none);
            pthread_sigmask(SIG_SETMASK, &none, NULL);   /* signals wapas on */
            close(pipefd[0]);
            close(fifo_fd);
            dup2(pipefd[1], STDOUT_FILENO);
            close(pipefd[1]);
            execl("./flight", "flight", ids[i], types[i], (char *)NULL);
            perror("execl");
            _exit(1);
        }
        started = i + 1;
        printf("[dispatcher] started %s (pid %d)\n", ids[i], pids[i]);

        idx[i] = i;
        pthread_t t;
        pthread_create(&t, &attr, watcher, &idx[i]);
        usleep(500000);
    }
    pthread_attr_destroy(&attr);
    return NULL;
}

int main(void) {
    struct sigaction sc = {0};
    sc.sa_handler = on_sigchld;
    sigemptyset(&sc.sa_mask);
    sc.sa_flags = SA_RESTART;
    sigaction(SIGCHLD, &sc, NULL);

    struct sigaction si = {0};
    si.sa_handler = on_sigint;
    sigemptyset(&si.sa_mask);
    sigaction(SIGINT, &si, NULL);

    if (mkfifo(FIFO_LANDED, 0666) == -1 && errno != EEXIST) {
        perror("mkfifo");
        return 1;
    }
    fifo_fd = open(FIFO_LANDED, O_RDWR);
    if (fifo_fd == -1) { perror("open fifo"); return 1; }

    if (pipe(pipefd) == -1) { perror("pipe"); return 1; }
    in = fdopen(pipefd[0], "r");

    pthread_t rd, dp;
    pthread_create(&rd, NULL, reader, NULL);
    pthread_create(&dp, NULL, dispatcher, NULL);

    pthread_join(dp, NULL);                 /* dispatcher ka kaam khatam */
    close(pipefd[1]);                       /* ab reader ko EOF mil sakta hai */

    if (stop) {
        printf("\n[controller] SIGINT received, stopping flights\n");
        for (int i = 0; i < started; i++)
            kill(pids[i], SIGTERM);
    }

    while (reaped < started)                /* SIGCHLD handler sab reap karega */
        usleep(10000);

    pthread_join(rd, NULL);
    usleep(800000);                         /* detached watchers ko print karne do */

    fclose(in);
    close(fifo_fd);
    unlink(FIFO_LANDED);
    printf("[controller] all %d flights reaped, FIFO removed\n", (int)reaped);
    return 0;
}
