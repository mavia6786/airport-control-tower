
#include <stdio.h>
#include <time.h>

#include <stdlib.h>

#include <string.h>

#include <unistd.h>

#include <signal.h>

#include <errno.h>

#include <fcntl.h>

#include <poll.h>

#include <pthread.h>

#include <semaphore.h>

#include <sys/stat.h>

#include <sys/wait.h>



#define FIFO_RWY  "/tmp/atc_weather_rwy"

#define FIFO_GATE "/tmp/atc_weather_gate"

#define FIFO_SLOT "/tmp/atc_slotreq"



#define MAX_SLOTS 64

#define QSIZE     32

#define SLOT_LEN  10



typedef struct { char flight[16]; int time; char type; } req_t;

typedef struct { int used; char flight[16]; int time; char type; } slot_t;



static volatile sig_atomic_t running = 1;

static volatile sig_atomic_t change_wx = 0;
static time_t manual_until = 0;



static int rwy_fd, gate_fd;

static FILE *wx_in;



static pthread_mutex_t wx_lock = PTHREAD_MUTEX_INITIALIZER;

static char cur_state[16] = "CLEAR";



static pthread_mutex_t slot_lock = PTHREAD_MUTEX_INITIALIZER;

static sem_t pending;

static req_t queue[QSIZE];

static int q_head = 0, q_tail = 0, q_count = 0;
static slot_t table[MAX_SLOTS];

static void on_sigint(int s)  { (void)s; running = 0; }
static void on_sigusr1(int s) { (void)s; change_wx = 1; }

static int make_fifo(const char *path) {
    unlink(path);
    if (mkfifo(path, 0666) == -1) { perror(path); return -1; }
    return open(path, O_RDWR | O_NONBLOCK);
}

static void publish(const char *state, int vis, int wind) {
    char msg[128];
    int closed = (strcmp(state, "STORM") == 0 || strcmp(state, "FOG") == 0);
    int n = snprintf(msg, sizeof msg, "%s %d %d %s\n",
                     state, vis, wind, closed ? "CLOSED" : "ALLOWED");
    pthread_mutex_lock(&wx_lock);
    snprintf(cur_state, sizeof cur_state, "%s", state);
    if (write(rwy_fd, msg, n) < 0) { }
    if (write(gate_fd, msg, n) < 0) { }
    pthread_mutex_unlock(&wx_lock);
    printf("[weather] %s", msg);
    fflush(stdout);
}

static void get_state(char *out, size_t len) {
    pthread_mutex_lock(&wx_lock);
    snprintf(out, len, "%s", cur_state);
    pthread_mutex_unlock(&wx_lock);
}



static void *weather_thread(void *arg) {

    (void)arg;

    char line[128], st[16];

    int vis, wind;

    while (running && fgets(line, sizeof line, wx_in)) {

        if (sscanf(line, "%15s %d %d", st, &vis, &wind) == 3)

        {
            int manual;
            pthread_mutex_lock(&wx_lock);
            manual = (time(NULL) < manual_until);
            pthread_mutex_unlock(&wx_lock);
            if (!manual) publish(st, vis, wind);
        }

    }

    return NULL;

}



static void *allocator_thread(void *arg) {

    int id = (int)(long)arg;

    char st[16];

    for (;;) {

        while (sem_wait(&pending) == -1 && errno == EINTR) { }

        if (!running) break;



        pthread_mutex_lock(&slot_lock);

        req_t r = queue[q_head];

        q_head = (q_head + 1) % QSIZE;

        q_count--;

        pthread_mutex_unlock(&slot_lock);



        get_state(st, sizeof st);

        if (strcmp(st, "STORM") == 0 || strcmp(st, "FOG") == 0) {

            printf("[alloc %d] %s DENIED (%s, runway closed)\n", id, r.flight, st);

            fflush(stdout);

            continue;

        }



        sigset_t blk, oldm;
        sigemptyset(&blk);
        sigaddset(&blk, SIGINT);
        sigaddset(&blk, SIGUSR1);
        pthread_sigmask(SIG_BLOCK, &blk, &oldm);
        pthread_mutex_lock(&slot_lock);

        int i = r.time / SLOT_LEN;

        if (i < 0) i = 0;
        while (i < MAX_SLOTS && table[i].used) i++;
        int ok = (i < MAX_SLOTS);
        if (ok) {
            table[i].used = 1;
            snprintf(table[i].flight, sizeof table[i].flight, "%s", r.flight);
            table[i].time = i * SLOT_LEN;
            table[i].type = r.type;
        }
        pthread_mutex_unlock(&slot_lock);
        pthread_sigmask(SIG_SETMASK, &oldm, NULL);

        if (ok)
            printf("[alloc %d] %s %c -> slot at minute %d\n",
                   id, r.flight, r.type, i * SLOT_LEN);
        else
            printf("[alloc %d] %s no free slot\n", id, r.flight);
        fflush(stdout);
    }
    return NULL;
}

static void *logger_thread(void *arg) {
    (void)arg;
    char st[16];
    while (running) {
        sleep(5);
        if (!running) break;
        pthread_mutex_lock(&slot_lock);
        int used = 0;
        for (int i = 0; i < MAX_SLOTS; i++) used += table[i].used;
        int qc = q_count;
        pthread_mutex_unlock(&slot_lock);
        get_state(st, sizeof st);
        printf("[log] weather=%s slots_used=%d queued=%d\n", st, used, qc);
        fflush(stdout);
    }
    return NULL;
}



static void handle_requests(char *buf) {

    char *save;

    char *line = strtok_r(buf, "\n", &save);

    while (line) {

        req_t r;

        char type;

        if (sscanf(line, "%15s %d %c", r.flight, &r.time, &type) == 3 &&

            (type == 'A' || type == 'D')) {

            r.type = type;

            int ok = 0;

            pthread_mutex_lock(&slot_lock);

            if (q_count < QSIZE) {

                queue[q_tail] = r;

                q_tail = (q_tail + 1) % QSIZE;

                q_count++;

                ok = 1;

            }

            pthread_mutex_unlock(&slot_lock);

            if (ok) sem_post(&pending);

            else printf("[slotreq] queue full, dropped %s\n", r.flight);

        } else {

            printf("[slotreq] bad request: %s\n", line);

        }

        line = strtok_r(NULL, "\n", &save);

    }

}



int main(void) {

    struct sigaction sa;

    memset(&sa, 0, sizeof sa);

    sigemptyset(&sa.sa_mask);

    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
    sa.sa_handler = on_sigusr1;
    sigaction(SIGUSR1, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    rwy_fd  = make_fifo(FIFO_RWY);
    gate_fd = make_fifo(FIFO_GATE);
    int slot_fd = make_fifo(FIFO_SLOT);
    if (rwy_fd < 0 || gate_fd < 0 || slot_fd < 0) return 1;

    int fd[2];
    if (pipe(fd) == -1) { perror("pipe"); return 1; }

    pid_t pid = fork();
    if (pid == 0) {
        close(fd[0]);
        dup2(fd[1], STDOUT_FILENO);
        close(fd[1]);
        execl("./wxgen", "wxgen", (char *)NULL);
        perror("exec");
        _exit(1);
    }
    close(fd[1]);
    wx_in = fdopen(fd[0], "r");

    sem_init(&pending, 0, 0);

    sigset_t set, old;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, &old);

    pthread_t wthr, a1, a2, lthr;
    pthread_create(&wthr, NULL, weather_thread, NULL);
    pthread_create(&a1, NULL, allocator_thread, (void *)1L);
    pthread_create(&a2, NULL, allocator_thread, (void *)2L);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&lthr, &attr, logger_thread, NULL);
    pthread_attr_destroy(&attr);

    pthread_sigmask(SIG_SETMASK, &old, NULL);

    printf("weather_mgr pid %d | Ctrl+C = stop | kill -USR1 %d = change weather\n",
           getpid(), getpid());
    printf("slot requests: echo \"F101 30 A\" > /tmp/atc_slotreq\n");

    const char *cycle[] = {"CLEAR", "RAIN", "FOG", "STORM"};
    int ci = 0;
    struct pollfd pfd = { slot_fd, POLLIN, 0 };
    char buf[256];

    while (running) {
        if (change_wx) {
            change_wx = 0;
            ci = (ci + 1) % 4;
            pthread_mutex_lock(&wx_lock);
            manual_until = time(NULL) + 15;
            pthread_mutex_unlock(&wx_lock);
            publish(cycle[ci], 5, 20);
        }
        int pr = poll(&pfd, 1, 200);
        if (pr > 0 && (pfd.revents & POLLIN)) {
            ssize_t n = read(slot_fd, buf, sizeof buf - 1);
            if (n > 0) {
                buf[n] = '\0';
                handle_requests(buf);
       }
        }
    }

    printf("\nshutting down...\n");
    kill(pid, SIGTERM);
    waitpid(pid, NULL, 0);
    sem_post(&pending);
    sem_post(&pending);
    pthread_join(wthr, NULL);
    pthread_join(a1, NULL);
    pthread_join(a2, NULL);

    fclose(wx_in);
    close(rwy_fd); close(gate_fd); close(slot_fd);
    unlink(FIFO_RWY); unlink(FIFO_GATE); unlink(FIFO_SLOT);
    sem_destroy(&pending);
    return 0;
}
