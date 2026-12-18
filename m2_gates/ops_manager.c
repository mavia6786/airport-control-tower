
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#define JOBS 3
#define MAX_GATES 2
#define FIFO_GATEREADY "/tmp/atc_gateready"

static char *flights[JOBS]   = {"FL101", "FL202", "FL303"};
static char *tasks[JOBS]     = {"FUEL", "BAGGAGE", "BOARDING"};
static char *durations[JOBS] = {"3", "4", "2"};

static volatile sig_atomic_t stop = 0;
static volatile sig_atomic_t alarm_tick = 0;
static int active_gates = 0;

static sem_t gate_sem;
static pthread_mutex_t queue_mtx = PTHREAD_MUTEX_INITIALIZER;
static int pipefd[2];
static int fifo_ready_fd = -1;
static FILE *in;

static void on_sigalrm(int sig) { (void)sig; alarm_tick = 1; }
static void on_sigint(int sig)  { (void)sig; stop = 1; }

static void block_signals(void) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGINT);
    sigaddset(&s, SIGALRM);
    pthread_sigmask(SIG_BLOCK, &s, NULL);
}

/* M4: Reader thread */
static void *reader_thread(void *arg) {
    (void)arg;
    block_signals();
    char buf[256];
    while (fgets(buf, sizeof buf, in) != NULL) {
        printf("[m2-reader] %s", buf);
    }
    return NULL;
}

/* M4: Monitor thread */
static void *monitor_thread(void *arg) {
    (void)arg;
    block_signals();
    while (!stop) {
        usleep(200000);
        if (alarm_tick) {
            alarm_tick = 0;
            pthread_mutex_lock(&queue_mtx);
            printf("[m2-timer] active gates in use: %d/%d\n", active_gates, MAX_GATES);
            pthread_mutex_unlock(&queue_mtx);
        }
    }
    return NULL;
}

/* Har flight ka apna worker thread: gate lo -> fork/exec -> waitpid -> gate free karo */
static void *gate_worker(void *arg) {
    int i = *(int *)arg;
    free(arg);
    block_signals();

    printf("[ops manager] %s waiting for free gate...\n", flights[i]);
    sem_wait(&gate_sem);
    if (stop) {
        sem_post(&gate_sem);
        return NULL;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        sem_post(&gate_sem);
        return NULL;
    }
    if (pid == 0) {
        sigset_t none;
        sigemptyset(&none);
        pthread_sigmask(SIG_SETMASK, &none, NULL);
        close(pipefd[0]);
        if (fifo_ready_fd >= 0) close(fifo_ready_fd);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execl("./groundcrew", "groundcrew", flights[i], tasks[i], durations[i], (char *)NULL);
        perror("execl");
        _exit(1);
    }

    pthread_mutex_lock(&queue_mtx);
    active_gates++;
    pthread_mutex_unlock(&queue_mtx);

    printf("[ops manager] started %s (%s) on gate, PID %d\n", flights[i], tasks[i], pid);

    if (fifo_ready_fd >= 0) {
        char msg[64];
        int n = snprintf(msg, sizeof msg, "%s GATE_READY\n", flights[i]);
        if (write(fifo_ready_fd, msg, n) < 0) perror("write fifo_ready");
    }

    int status;
    waitpid(pid, &status, 0);

    pthread_mutex_lock(&queue_mtx);
    active_gates--;
    pthread_mutex_unlock(&queue_mtx);

    sem_post(&gate_sem);   /* Gate foran free! */
    if (WIFEXITED(status)) {
        printf("[ops manager] PID %d (%s) finished, exit code %d (gate freed)\n",
               pid, flights[i], WEXITSTATUS(status));
    }
    return NULL;
}

int main(void) {
    sem_init(&gate_sem, 0, MAX_GATES);

    struct sigaction sa = {0};
    sa.sa_handler = on_sigalrm;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGALRM, &sa, NULL);

    struct sigaction si = {0};
    si.sa_handler = on_sigint;
    sigemptyset(&si.sa_mask);
    sigaction(SIGINT, &si, NULL);

    struct itimerval timer;
    timer.it_value.tv_sec = 1;
    timer.it_value.tv_usec = 0;
    timer.it_interval.tv_sec = 1;
    timer.it_interval.tv_usec = 0;
    setitimer(ITIMER_REAL, &timer, NULL);

    if (mkfifo(FIFO_GATEREADY, 0666) == -1 && errno != EEXIST)
        perror("mkfifo gateready");
    fifo_ready_fd = open(FIFO_GATEREADY, O_RDWR);

    if (pipe(pipefd) == -1) {
        perror("pipe");
        return 1;
    }
    in = fdopen(pipefd[0], "r");

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);

    pthread_t rd, mon, workers[JOBS];
    pthread_create(&rd, NULL, reader_thread, NULL);
    pthread_create(&mon, &attr, monitor_thread, NULL);
    pthread_attr_destroy(&attr);

    for (int i = 0; i < JOBS; i++) {
        int *idx = malloc(sizeof(int));
        *idx = i;
        pthread_create(&workers[i], NULL, gate_worker, idx);
    }

    for (int i = 0; i < JOBS; i++) {
        pthread_join(workers[i], NULL);
    }

    stop = 1;
    close(pipefd[1]);
    pthread_join(rd, NULL);
    pthread_join(mon, NULL);

    fclose(in);
    if (fifo_ready_fd >= 0) close(fifo_ready_fd);
    unlink(FIFO_GATEREADY);
    sem_destroy(&gate_sem);
    pthread_mutex_destroy(&queue_mtx);
    printf("[ops manager] all gates cleaned up, FIFO removed.\n");
    return 0;
}