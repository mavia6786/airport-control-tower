#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define NFLIGHTS 3
#define MAX_RUNWAYS 1
#define FIFO_LANDED "/tmp/atc_landed"

static const char *ids[NFLIGHTS]   = {"FL303", "FL101", "FL202"};
static const char *types[NFLIGHTS] = {"ARRIVAL", "ARRIVAL", "DEPARTURE"};
static pid_t pids[NFLIGHTS];
static volatile sig_atomic_t done[NFLIGHTS];
static volatile sig_atomic_t reaped = 0;
static volatile sig_atomic_t stop = 0;
static int started = 0;
static int fifo_fd;
static int pipefd[2];
static FILE *in;

/* M5: Synchronization primitives */
static sem_t runway_sem;
static pthread_mutex_t table_mtx = PTHREAD_MUTEX_INITIALIZER;
static char flight_state[NFLIGHTS][32] = {"WAITING", "WAITING", "WAITING"};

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

static void block_signals(void) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGINT);
    sigaddset(&s, SIGCHLD);
    pthread_sigmask(SIG_BLOCK, &s, NULL);
}

static int find_flight(const char *id) {
    for (int i = 0; i < NFLIGHTS; i++)
        if (strcmp(ids[i], id) == 0) return i;
    return -1;
}

/* M4: watcher thread (detached) */
static void *watcher(void *arg) {
    int i = *(int *)arg;
    block_signals();
    while (!done[i] && !stop) {
        usleep(700000);
        pthread_mutex_lock(&table_mtx);
        if (!done[i])
            printf("[watcher] %s state=%s\n", ids[i], flight_state[i]);
        pthread_mutex_unlock(&table_mtx);
    }
    printf("[watcher] %s finished\n", ids[i]);
    sem_post(&runway_sem);   /* runway slot free karo jab flight khatam ho */
    return NULL;
}

/* M4: reader thread */
static void *reader(void *arg) {
    (void)arg;
    block_signals();
    char buf[256];
    while (fgets(buf, sizeof buf, in) != NULL) {
        printf("[reader] got: %s", buf);

        char id[32], type[32], state[32];
        if (sscanf(buf, "%31s %31s %31s", id, type, state) == 3) {
            int idx = find_flight(id);
            if (idx >= 0) {
                pthread_mutex_lock(&table_mtx);
                strncpy(flight_state[idx], state, sizeof(flight_state[idx]) - 1);
                pthread_mutex_unlock(&table_mtx);
            }
            if (strcmp(type, "ARRIVAL") == 0 && strcmp(state, "CLEARED") == 0) {
                char msg[80];
                int n = snprintf(msg, sizeof msg, "%s LANDED\n", id);
                if (write(fifo_fd, msg, n) < 0)
                    perror("write fifo");
            }
        }
    }
    return NULL;
}

/* M4: dispatcher thread */
static void *dispatcher(void *arg) {
    (void)arg;
    static int idx[NFLIGHTS];
    block_signals();

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    for (int i = 0; i < NFLIGHTS && !stop; i++) {
        printf("[dispatcher] %s waiting for runway...\n", ids[i]);
        sem_wait(&runway_sem);   /* M5: wait until runway is free */
        if (stop) {
            sem_post(&runway_sem);
            break;
        }

        pids[i] = fork();
        if (pids[i] < 0) {
            perror("fork");
            sem_post(&runway_sem);
            break;
        }
        if (pids[i] == 0) {
            sigset_t none;
            sigemptyset(&none);
            pthread_sigmask(SIG_SETMASK, &none, NULL);
            close(pipefd[0]);
            close(fifo_fd);
            dup2(pipefd[1], STDOUT_FILENO);
            close(pipefd[1]);
            execl("./flight", "flight", ids[i], types[i], (char *)NULL);
            perror("execl");
            _exit(1);
        }

        pthread_mutex_lock(&table_mtx);
        started = i + 1;
        strncpy(flight_state[i], "DISPATCHED", sizeof(flight_state[i]) - 1);
        pthread_mutex_unlock(&table_mtx);

        printf("[dispatcher] started %s (pid %d) on runway\n", ids[i], pids[i]);

        idx[i] = i;
        pthread_t t;
        pthread_create(&t, &attr, watcher, &idx[i]);
        usleep(200000);
    }
    pthread_attr_destroy(&attr);
    return NULL;
}

int main(void) {
    sem_init(&runway_sem, 0, MAX_RUNWAYS);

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

    pthread_join(dp, NULL);
    close(pipefd[1]);

    if (stop) {
        printf("\n[controller] SIGINT received, stopping flights\n");
        pthread_mutex_lock(&table_mtx);
        int s = started;
        pthread_mutex_unlock(&table_mtx);
        for (int i = 0; i < s; i++)
            kill(pids[i], SIGTERM);
    }

    while (reaped < started)
        usleep(10000);

    pthread_join(rd, NULL);
    usleep(800000);

    fclose(in);
    close(fifo_fd);
    unlink(FIFO_LANDED);
    sem_destroy(&runway_sem);
    pthread_mutex_destroy(&table_mtx);
    printf("[controller] all %d flights reaped, FIFO removed\n", (int)reaped);
    return 0;
}
