/* radar_engine.c - Module 1: Radar Tracking Engine (Member 1, Mavia Chaudhary)
 *
 * Takes an admitted flight (from M2 on FIFO /tmp/atc_flights), splits its route
 * into N legs, runs one legtrack child per leg slice (fork + exec, radar bytes
 * come back over a pipe), follows progress, re-queues failed legs and reports
 * every finished leg to M3 on FIFO /tmp/atc_legdone. M3 asks for a re-track of
 * a bad leg on FIFO /tmp/atc_retry.
 *
 *  M1 processes : legtrack child per leg slice, sentinel per flight (group leader)
 *  M2 IPC       : pipe legtrack->engine, FIFOs atc_flights / atc_legdone / atc_retry
 *  M3 signals   : SIGCHLD reaper (WNOHANG), SIGINT clean shutdown, SIGPIPE ignored
 *  M4 threads   : dispatcher, progress-reader, per-leg watchers (DETACHED attr),
 *                 FIFO listener threads, stdin command thread
 *  M5 sync      : semaphore track_sem = 4 parallel radar tracks,
 *                 mutex tbl = flight / leg table (+ condition variable for the queue)
 *  M6 algorithm : FCFS vs Round Robin (fixed KB quantum) for dispatching legs
 *  Extra feature: one process group per flight, killpg SIGSTOP / SIGCONT / SIGTERM
 *
 * Everything the GUI needs is printed on stdout as one line per event: "EV ...".
 * Commands (GUI or terminal) are read from stdin, see handle_command(). */
#define _GNU_SOURCE
#include <ctype.h>
#include <strings.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "atc_m1.h"
#include "sha256.h"

/* ------------------------------------------------------------------ types */
enum { L_QUEUED, L_RUNNING, L_DONE, L_FAILED, L_DIVERTED };
static const char *LSTATE[] = { "QUEUED", "RUNNING", "DONE", "FAILED", "DIVERTED" };

typedef struct {
    int   state;
    long  base, len;          /* byte range of this leg inside the feed file    */
    long  done;               /* bytes safely copied (resume point)             */
    long  prog;               /* last progress seen from the running child      */
    int   attempts;           /* abnormal exits so far                          */
    int   slices;             /* children started for this leg                  */
    pid_t pid;                /* current child, 0 when none                     */
    long  enq_ms;             /* time it entered the ready queue                */
    long  wait_ms;            /* total time spent waiting in the ready queue    */
    char  path[256];          /* temp leg file given to M3                      */
    char  sha[65];            /* expected SHA-256 of this leg's feed range      */
} Leg;

typedef struct {
    int   used;
    char  id[32], callsign[32];
    int   nlegs, prio, bw;    /* bw = radio bandwidth share in KB/s from M2     */
    int   held, diverted, ndone, failed, tracked_sent;
    pid_t pgid;               /* process group of all legtrack children         */
    char  feed[300];
    long  t_admit;
    Leg   legs[MAX_LEGS];
} Flight;

typedef struct { int f, l; } QEnt;

/* -------------------------------------------------------------- globals */
static Flight fl[MAX_FLIGHTS];
static int    nfl;
static QEnt   rq[MAX_FLIGHTS * MAX_LEGS];
static int    rq_n;

static pthread_mutex_t tbl = PTHREAD_MUTEX_INITIALIZER;   /* M5: leg table */
static pthread_cond_t  qcv = PTHREAD_COND_INITIALIZER;
static sem_t           track_sem;                          /* M5: 4 tracks  */
static pthread_mutex_t out_mtx = PTHREAD_MUTEX_INITIALIZER;

static volatile sig_atomic_t stop_flag;
static volatile sig_atomic_t stdin_eof;
static volatile int          forks_total;      /* children created (under tbl)   */
static volatile int          reaped_total;     /* children reaped by SIGCHLD     */
static volatile int          watchers_live;

static int    policy = POLICY_FCFS;
static long   quantum_kb = 4;
static double speed = 1.0;
static int    exit_idle;
static int    flights_seen;

static char feed_dir[200] = FEED_DIR_DEFAULT;
static char leg_dir[200]  = LEG_DIR_DEFAULT;
static char legtrack_path[320];

static int fd_flights = -1, fd_legdone = -1, fd_retry = -1;
static int made_flights, made_legdone, made_retry;

/* ------------------------------------------------------------- event out */
static void ev(const char *fmt, ...)
{
    va_list ap;
    pthread_mutex_lock(&out_mtx);
    fputs("EV ", stdout);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    fflush(stdout);
    pthread_mutex_unlock(&out_mtx);
}

/* --------------------------------------- SIGCHLD reaper (M3 signals item)
 * The handler reaps every ended child with waitpid(WNOHANG), decides "done"
 * or "failed" from the wait status and wakes the watcher thread of that leg
 * with sem_post (async-signal-safe). A child that ends before the dispatcher
 * has registered its pid is parked in an orphan table and claimed later. */
#define NWS 16
typedef struct {
    volatile int pid;         /* 0 = free                                   */
    volatile int status;
    volatile int result;      /* 0 running, 1 done, 2 failed                */
    sem_t        exited;
} WSlot;
static WSlot ws[NWS];

typedef struct { volatile int valid, pid, status; } Orphan;
#define NORPH 64
static Orphan orph[NORPH];
static volatile int orph_next;

static void deliver(int w, int status)
{
    ws[w].status = status;
    ws[w].result = (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 1 : 2;
    sem_post(&ws[w].exited);
}

static void on_sigchld(int sig)
{
    (void)sig;
    int saved = errno, st;
    pid_t p;
    while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
        int hit = 0;
        for (int i = 0; i < NWS; i++)
            if (ws[i].pid == p) { deliver(i, st); hit = 1; break; }
        if (!hit) {
            int k = orph_next++ % NORPH;
            orph[k].pid = p;
            orph[k].status = st;
            __sync_synchronize();
            orph[k].valid = 1;
            /* the dispatcher may have registered the pid meanwhile */
            for (int i = 0; i < NWS; i++)
                if (ws[i].pid == p &&
                    __sync_bool_compare_and_swap(&orph[k].valid, 1, 0)) {
                    deliver(i, st);
                    break;
                }
        }
        __sync_fetch_and_add(&reaped_total, 1);
    }
    errno = saved;
}

static void on_sigint(int sig) { (void)sig; stop_flag = 1; }

static void claim_orphans(int w, int pid)
{
    for (int k = 0; k < NORPH; k++)
        if (orph[k].valid && orph[k].pid == pid &&
            __sync_bool_compare_and_swap(&orph[k].valid, 1, 0)) {
            deliver(w, orph[k].status);
            return;
        }
}

static void block_signals(void)           /* worker threads never take them */
{
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGINT);
    sigaddset(&s, SIGCHLD);
    pthread_sigmask(SIG_BLOCK, &s, NULL);
}

/* ------------------------------------------------------------ helpers */
static int find_flight(const char *id)
{
    for (int i = 0; i < nfl; i++)
        if (fl[i].used && strcmp(fl[i].id, id) == 0) return i;
    return -1;
}

static int split(char *line, char **tok, int max)   /* thread-safe word splitter */
{
    int n = 0;
    char *save = NULL;
    for (char *s = strtok_r(line, " \t\r\n", &save); s && n < max;
         s = strtok_r(NULL, " \t\r\n", &save))
        tok[n++] = s;
    return n;
}

static void rq_push(int f, int l)             /* caller holds tbl */
{
    if (rq_n < (int)(sizeof rq / sizeof rq[0])) {
        rq[rq_n].f = f;
        rq[rq_n].l = l;
        rq_n++;
    }
    fl[f].legs[l].enq_ms = now_ms();
}

static void rq_drop_flight(int f)             /* caller holds tbl */
{
    int j = 0;
    for (int i = 0; i < rq_n; i++)
        if (rq[i].f != f) rq[j++] = rq[i];
    rq_n = j;
}

static int rq_pick(void)                      /* first queued leg of a flight that is not held */
{
    for (int i = 0; i < rq_n; i++)
        if (!fl[rq[i].f].held) return i;
    return -1;
}

static void make_leg_path(char *dst, size_t n, const char *id, int leg)
{
    snprintf(dst, n, "%s/%s_leg%02d.log", leg_dir, id, leg);
}

/* radar feed: 64-byte text records, deterministic per flight id */
static int feed_ensure(const char *path, const char *id, int nlegs)
{
    long want = (long)nlegs * LEG_BYTES;
    struct stat sb;
    if (stat(path, &sb) == 0 && sb.st_size == want) return 0;

    FILE *fp = fopen(path, "wb");
    if (!fp) return -1;
    unsigned seed = 2166136261u;
    for (const char *p = id; *p; p++) seed = (seed ^ (unsigned char)*p) * 16777619u;
    double lat = 20.0 + (seed % 400) / 10.0, lon = 60.0 + ((seed >> 8) % 600) / 10.0;
    long nrec = (long)nlegs * RECS_PER_LEG;
    for (long r = 0; r < nrec; r++) {
        seed = seed * 1103515245u + 12345u;
        lat += ((int)((seed >> 16) % 21) - 10) / 1000.0;
        seed = seed * 1103515245u + 12345u;
        lon += ((int)((seed >> 16) % 21) - 10) / 1000.0;
        char tmp[80], rec[REC_SIZE];
        snprintf(tmp, sizeof tmp, "R%06ld %-7.7s %+08.4f %+09.4f A%05u S%03u H%03u",
                 r, id, lat, lon, 3000u + (seed >> 12) % 33000u,
                 120u + (seed >> 20) % 400u, (seed >> 4) % 360u);
        memset(rec, ' ', sizeof rec);
        memcpy(rec, tmp, strlen(tmp) < REC_SIZE - 1 ? strlen(tmp) : REC_SIZE - 1);
        rec[REC_SIZE - 1] = '\n';
        fwrite(rec, 1, sizeof rec, fp);
    }
    fclose(fp);
    return 0;
}

static void send_legdone(Flight *F, int l)    /* M1 -> M3 */
{
    char msg[512];
    int n = snprintf(msg, sizeof msg, "%s %d %s %s %d\n", F->id, l,
                     F->legs[l].path, F->legs[l].sha, F->nlegs);
    if (write(fd_legdone, msg, (size_t)n) < 0)
        ev("WARN legdone_write %s", strerror(errno));
}

static void kill_group(Flight *F, int sig)    /* extra feature: killpg */
{
    if (F->pgid > 0) killpg(F->pgid, sig);
}

static void end_group(Flight *F)              /* flight over: stop its group leader */
{
    if (F->pgid > 0) {
        killpg(F->pgid, SIGTERM);
        killpg(F->pgid, SIGCONT);
        F->pgid = 0;
    }
}

static int flight_active(Flight *F)
{
    return F->used && !F->diverted && !F->failed && F->ndone < F->nlegs;
}

/* ------------------------------------------------------------ admission */
static pid_t spawn_sentinel(void)             /* caller holds tbl; pgid owner for a flight */
{
    pid_t p = fork();
    if (p == 0) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGINT, SIG_DFL);               /* handlers are inherited by fork: undo them */
        signal(SIGTERM, SIG_DFL);
        signal(SIGCHLD, SIG_DFL);
        setpgid(0, 0);
        for (;;) pause();
    }
    if (p > 0) {
        setpgid(p, p);
        forks_total++;
    }
    return p;
}

static int admit(const char *id, const char *callsign, int nlegs, int prio, int bw,
                 const char *src)
{
    pthread_mutex_lock(&tbl);
    if (nlegs < 1 || nlegs > MAX_LEGS || strlen(id) > 20) {
        pthread_mutex_unlock(&tbl);
        ev("REJECT %s bad_route_size", id);
        return -1;
    }
    int f = find_flight(id);
    if (f >= 0) {
        int busy = flight_active(&fl[f]);
        for (int l = 0; l < fl[f].nlegs; l++)
            if (fl[f].legs[l].pid > 0) busy = 1;       /* old children still being reaped */
        if (busy) {
            pthread_mutex_unlock(&tbl);
            ev("REJECT %s already_tracking", id);
            return -1;
        }
    }
    if (f < 0) {
        if (nfl >= MAX_FLIGHTS) {
            pthread_mutex_unlock(&tbl);
            ev("REJECT %s table_full", id);
            return -1;
        }
        f = nfl++;
    }
    Flight *F = &fl[f];
    memset(F, 0, sizeof *F);
    F->used = 1;
    snprintf(F->id, sizeof F->id, "%s", id);
    snprintf(F->callsign, sizeof F->callsign, "%s", callsign);
    F->nlegs = nlegs;
    F->prio = prio;
    F->bw = bw > 0 ? bw : 32;
    snprintf(F->feed, sizeof F->feed, "%s/%s.feed", feed_dir, id);
    F->t_admit = now_ms();

    if (feed_ensure(F->feed, id, nlegs) < 0) {
        F->used = 0;
        pthread_mutex_unlock(&tbl);
        ev("REJECT %s feed_unavailable", id);
        return -1;
    }
    F->pgid = spawn_sentinel();
    if (F->pgid < 0) F->pgid = 0;

    ev("ADMIT %s %s %d %d %d %s %ld %s", F->id, F->callsign, F->nlegs, F->prio, F->bw,
       policy == POLICY_RR ? "RR" : "FCFS", quantum_kb, src);
    for (int l = 0; l < nlegs; l++) {
        Leg *L = &F->legs[l];
        L->state = L_QUEUED;
        L->base = (long)l * LEG_BYTES;
        L->len = LEG_BYTES;
        make_leg_path(L->path, sizeof L->path, id, l);
        unlink(L->path);
        if (sha256_file_range(F->feed, L->base, L->len, L->sha) < 0) strcpy(L->sha, "0");
        ev("LEG_QUEUE %s %d %ld", F->id, l, L->len);
        rq_push(f, l);
    }
    flights_seen++;
    pthread_cond_broadcast(&qcv);
    pthread_mutex_unlock(&tbl);
    return f;
}

/* -------------------------------------------------- progress-reader thread */
typedef struct RE {
    int fd, f, l, pid;
    char buf[128];
    int blen;
    struct RE *next;
} RE;
static RE *re_head;
static pthread_mutex_t re_mtx = PTHREAD_MUTEX_INITIALIZER;

static void re_add(int fd, int f, int l, int pid)
{
    RE *r = calloc(1, sizeof *r);
    if (!r) { close(fd); return; }
    r->fd = fd; r->f = f; r->l = l; r->pid = pid;
    pthread_mutex_lock(&re_mtx);
    r->next = re_head;
    re_head = r;
    pthread_mutex_unlock(&re_mtx);
}

static void progress_line(RE *r, const char *line)
{
    long n;
    if (sscanf(line, "P %ld", &n) != 1) return;
    pthread_mutex_lock(&tbl);
    Flight *F = &fl[r->f];
    Leg *L = &F->legs[r->l];
    if (L->state == L_RUNNING && L->pid == r->pid && n > L->prog) {
        L->prog = n;
        ev("LEG_PROGRESS %s %d %ld %ld", F->id, r->l, n, L->len);
    }
    pthread_mutex_unlock(&tbl);
}

static void *progress_reader(void *arg)
{
    (void)arg;
    block_signals();
    for (;;) {
        struct pollfd pf[MAX_PAR * 4];
        RE *tab[MAX_PAR * 4];
        int n = 0;
        pthread_mutex_lock(&re_mtx);
        for (RE *r = re_head; r && n < (int)(sizeof pf / sizeof pf[0]); r = r->next) {
            pf[n].fd = r->fd; pf[n].events = POLLIN; pf[n].revents = 0;
            tab[n++] = r;
        }
        pthread_mutex_unlock(&re_mtx);
        if (n == 0) {
            if (stop_flag) {
                pthread_mutex_lock(&re_mtx);
                int empty = (re_head == NULL);
                pthread_mutex_unlock(&re_mtx);
                if (empty) break;
            }
            usleep(20000);
            continue;
        }
        poll(pf, (nfds_t)n, 100);
        for (int i = 0; i < n; i++) {
            if (!(pf[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            RE *r = tab[i];
            char tmp[128];
            ssize_t got = read(r->fd, tmp, sizeof tmp);
            if (got > 0) {
                for (ssize_t k = 0; k < got; k++) {
                    if (tmp[k] == '\n') {
                        r->buf[r->blen] = '\0';
                        progress_line(r, r->buf);
                        r->blen = 0;
                    } else if (r->blen < (int)sizeof r->buf - 1) {
                        r->buf[r->blen++] = tmp[k];
                    }
                }
            } else if (got == 0 || (got < 0 && errno != EINTR && errno != EAGAIN)) {
                close(r->fd);
                pthread_mutex_lock(&re_mtx);
                for (RE **pp = &re_head; *pp; pp = &(*pp)->next)
                    if (*pp == r) { *pp = r->next; break; }
                pthread_mutex_unlock(&re_mtx);
                free(r);
            }
        }
    }
    return NULL;
}

/* ---------------------------------------- per-leg watcher (DETACHED thread) */
typedef struct { int f, l, w, pid; long start, slice; } WArg;

static void flight_tracked(Flight *F)         /* caller holds tbl */
{
    long wsum = 0;
    for (int i = 0; i < F->nlegs; i++) wsum += F->legs[i].wait_ms;
    F->tracked_sent = 1;
    ev("FLIGHT_TRACKED %s %d %ld %ld", F->id, F->nlegs, wsum / F->nlegs, now_ms() - F->t_admit);
    end_group(F);
}

static void *watcher(void *argp)
{
    WArg *a = argp;
    block_signals();
    while (sem_wait(&ws[a->w].exited) == -1 && errno == EINTR) ;

    pthread_mutex_lock(&tbl);
    Flight *F = &fl[a->f];
    Leg *L = &F->legs[a->l];
    int ok = (ws[a->w].result == 1);
    int status = ws[a->w].status;
    L->pid = 0;

    if (F->diverted) {
        L->state = L_DIVERTED;
        unlink(L->path);
        ev("LEG_DIVERTED %s %d", F->id, a->l);
    } else if (ok) {
        L->done = a->start + a->slice;
        L->prog = L->done;
        if (L->done >= L->len) {
            L->state = L_DONE;
            F->ndone++;
            ev("LEG_PROGRESS %s %d %ld %ld", F->id, a->l, L->len, L->len);
            ev("LEG_DONE %s %d %s %d", F->id, a->l, L->sha, L->slices);
            send_legdone(F, a->l);
            if (F->ndone == F->nlegs && !F->tracked_sent) flight_tracked(F);
        } else {
            L->state = L_QUEUED;
            ev("LEG_SLICE %s %d %ld %ld", F->id, a->l, L->done, L->len);
            rq_push(a->f, a->l);
        }
    } else {
        char why[48];
        if (WIFSIGNALED(status)) snprintf(why, sizeof why, "signal%d", WTERMSIG(status));
        else snprintf(why, sizeof why, "exit%d", WEXITSTATUS(status));
        ev("LEG_FAIL %s %d %s", F->id, a->l, why);
        if (++L->attempts <= MAX_ATTEMPTS) {
            L->done = L->prog > L->done ? L->prog : L->done;
            L->state = L_QUEUED;
            ev("LEG_REQUEUE %s %d %d %ld", F->id, a->l, L->attempts, L->done);
            rq_push(a->f, a->l);
        } else {
            L->state = L_FAILED;
            F->failed = 1;
            ev("LEG_ABORT %s %d", F->id, a->l);
            end_group(F);
        }
    }
    ws[a->w].result = 0;
    ws[a->w].pid = 0;
    pthread_cond_broadcast(&qcv);
    pthread_mutex_unlock(&tbl);

    sem_post(&track_sem);
    __sync_fetch_and_sub(&watchers_live, 1);
    free(a);
    return NULL;
}

/* ---------------------------------------------------- dispatcher thread */
static int launch(int f, int l)               /* caller holds tbl; returns 0 on success */
{
    Flight *F = &fl[f];
    Leg *L = &F->legs[l];
    int w = -1;
    for (int i = 0; i < NWS; i++)
        if (ws[i].pid == 0 && ws[i].result == 0) { w = i; break; }
    if (w < 0) return -1;

    long remaining = L->len - L->done;
    long slice = slice_bytes(policy, remaining, quantum_kb * 1024);
    int par = F->nlegs < MAX_PAR ? F->nlegs : MAX_PAR;
    long rate = (long)((double)F->bw * 1024.0 * speed / par);

    char a_base[24], a_start[24], a_len[24], a_rate[24];
    snprintf(a_base, sizeof a_base, "%ld", L->base);
    snprintf(a_start, sizeof a_start, "%ld", L->done);
    snprintf(a_len, sizeof a_len, "%ld", slice);
    snprintf(a_rate, sizeof a_rate, "%ld", rate);

    int pfd[2];
    if (pipe2(pfd, O_CLOEXEC) < 0) return -1;
    pid_t pgid = F->pgid;

    pid_t p = fork();
    if (p < 0) { close(pfd[0]); close(pfd[1]); return -1; }
    if (p == 0) {                              /* child: only async-signal-safe calls */
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        if (pgid > 0) setpgid(0, pgid);
        dup2(pfd[1], STDOUT_FILENO);
        execl(legtrack_path, "legtrack", F->feed, a_base, a_start, a_len,
              L->path, a_rate, (char *)NULL);
        _exit(127);
    }
    if (pgid > 0) setpgid(p, pgid);            /* parent side too: avoids the race */
    close(pfd[1]);
    forks_total++;
    ws[w].result = 0;
    ws[w].pid = p;                             /* register, then look for an early exit */
    __sync_synchronize();
    claim_orphans(w, p);

    L->state = L_RUNNING;
    L->pid = p;
    L->prog = L->done;
    L->slices++;
    long waited = now_ms() - L->enq_ms;
    L->wait_ms += waited;
    re_add(pfd[0], f, l, p);

    WArg *a = malloc(sizeof *a);
    a->f = f; a->l = l; a->w = w; a->pid = p; a->start = L->done; a->slice = slice;
    pthread_attr_t at;                         /* M4: non-default attribute = detached */
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    __sync_fetch_and_add(&watchers_live, 1);
    if (pthread_create(&t, &at, watcher, a) != 0) {
        __sync_fetch_and_sub(&watchers_live, 1);
        free(a);
        kill(p, SIGKILL);
        pthread_attr_destroy(&at);
        return -1;
    }
    pthread_attr_destroy(&at);

    ev("LEG_START %s %d %d %ld %ld %ld", F->id, l, (int)p, L->done, slice, waited);
    return 0;
}

static void *dispatcher(void *arg)
{
    (void)arg;
    block_signals();
    for (;;) {
        while (sem_wait(&track_sem) == -1 && errno == EINTR) ;
        pthread_mutex_lock(&tbl);
        int idx = -1;
        while (!stop_flag && (idx = rq_pick()) < 0)
            pthread_cond_wait(&qcv, &tbl);
        if (stop_flag) {
            pthread_mutex_unlock(&tbl);
            sem_post(&track_sem);
            break;
        }
        QEnt e = rq[idx];
        for (int i = idx; i < rq_n - 1; i++) rq[i] = rq[i + 1];
        rq_n--;
        if (launch(e.f, e.l) < 0) {
            ev("WARN launch_failed %s %d", fl[e.f].id, e.l);
            rq_push(e.f, e.l);
            pthread_mutex_unlock(&tbl);
            sem_post(&track_sem);
            usleep(100000);
            continue;
        }
        pthread_mutex_unlock(&tbl);
    }
    return NULL;
}

/* ------------------------------------------------ flight control commands */
static void do_hold(Flight *F)
{
    if (!flight_active(F) || F->held) return;
    long t0 = now_ms();
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    F->held = 1;
    kill_group(F, SIGSTOP);
    clock_gettime(CLOCK_MONOTONIC, &b);
    (void)t0;
    ev("HOLD %s %.3f", F->id, (b.tv_sec - a.tv_sec) * 1000.0 + (b.tv_nsec - a.tv_nsec) / 1e6);
}

static void do_resume(Flight *F)
{
    if (!F->held) return;
    F->held = 0;
    kill_group(F, SIGCONT);
    ev("RESUME %s", F->id);
    pthread_cond_broadcast(&qcv);
}

static void do_divert(Flight *F, int f)
{
    if (!F->used || F->diverted || F->ndone == F->nlegs) return;
    F->diverted = 1;
    F->held = 0;
    rq_drop_flight(f);
    if (F->pgid > 0) {
        killpg(F->pgid, SIGTERM);
        killpg(F->pgid, SIGCONT);              /* a stopped process only dies after SIGCONT */
        F->pgid = 0;
    }
    for (int l = 0; l < F->nlegs; l++) {
        Leg *L = &F->legs[l];
        if (L->state != L_RUNNING) {
            L->state = L_DIVERTED;
            unlink(L->path);
        }
    }
    ev("DIVERT %s", F->id);
    pthread_cond_broadcast(&qcv);
}

static void do_retry(const char *id, int leg, const char *who)
{
    pthread_mutex_lock(&tbl);
    int f = find_flight(id);
    if (f < 0 || leg < 0 || leg >= fl[f].nlegs) {
        pthread_mutex_unlock(&tbl);
        ev("WARN retry_unknown %s %d", id, leg);
        return;
    }
    Flight *F = &fl[f];
    Leg *L = &F->legs[leg];
    if (L->state == L_RUNNING || L->state == L_QUEUED || F->diverted) {
        pthread_mutex_unlock(&tbl);
        ev("WARN retry_ignored %s %d", id, leg);
        return;
    }
    if (L->state == L_DONE) F->ndone--;
    F->failed = 0;
    F->tracked_sent = 0;
    L->state = L_QUEUED;
    L->done = 0;
    L->prog = 0;
    L->attempts = 0;
    unlink(L->path);
    if (F->pgid <= 0) F->pgid = spawn_sentinel();
    ev("LEG_RETRY %s %d %s", F->id, leg, who);
    rq_push(f, leg);
    pthread_cond_broadcast(&qcv);
    pthread_mutex_unlock(&tbl);
}

static void snapshot(void)
{
    pthread_mutex_lock(&tbl);
    for (int f = 0; f < nfl; f++) {
        Flight *F = &fl[f];
        if (!F->used) continue;
        ev("FLIGHT %s %s %d %d %d %d %d %d", F->id, F->callsign, F->nlegs, F->ndone,
           F->held, F->diverted, F->failed, F->prio);
        for (int l = 0; l < F->nlegs; l++)
            ev("LEG %s %d %s %ld %ld %d", F->id, l, LSTATE[F->legs[l].state],
               F->legs[l].prog, F->legs[l].len, F->legs[l].slices);
    }
    ev("SNAPSHOT_END %s %ld %.2f", policy == POLICY_RR ? "RR" : "FCFS", quantum_kb, speed);
    pthread_mutex_unlock(&tbl);
}

static void handle_command(char *line)
{
    char *tok[8];
    int n = 0;
    n = split(line, tok, 8);
    if (n == 0) return;
    for (char *c = tok[0]; *c; c++) *c = (char)toupper((unsigned char)*c);

    if (!strcmp(tok[0], "TRACK") && n >= 3) {
        const char *cs = n >= 6 ? tok[5] : tok[1];
        admit(tok[1], cs, atoi(tok[2]), n >= 5 ? atoi(tok[4]) : 2, n >= 4 ? atoi(tok[3]) : 32, "cmd");
    } else if (!strcmp(tok[0], "HOLD") && n >= 2) {
        pthread_mutex_lock(&tbl);
        int f = find_flight(tok[1]);
        if (f >= 0) do_hold(&fl[f]);
        pthread_mutex_unlock(&tbl);
    } else if (!strcmp(tok[0], "RESUME") && n >= 2) {
        pthread_mutex_lock(&tbl);
        int f = find_flight(tok[1]);
        if (f >= 0) do_resume(&fl[f]);
        pthread_mutex_unlock(&tbl);
    } else if (!strcmp(tok[0], "DIVERT") && n >= 2) {
        pthread_mutex_lock(&tbl);
        int f = find_flight(tok[1]);
        if (f >= 0) do_divert(&fl[f], f);
        pthread_mutex_unlock(&tbl);
    } else if (!strcmp(tok[0], "HOLDALL") || !strcmp(tok[0], "RESUMEALL")) {
        int hold = !strcmp(tok[0], "HOLDALL");
        pthread_mutex_lock(&tbl);
        for (int f = 0; f < nfl; f++) {
            if (hold) do_hold(&fl[f]);
            else do_resume(&fl[f]);
        }
        pthread_mutex_unlock(&tbl);
    } else if (!strcmp(tok[0], "RETRY") && n >= 3) {
        do_retry(tok[1], atoi(tok[2]), "gui");
    } else if (!strcmp(tok[0], "POLICY") && n >= 2) {
        pthread_mutex_lock(&tbl);
        policy = (toupper((unsigned char)tok[1][0]) == 'R') ? POLICY_RR : POLICY_FCFS;
        if (n >= 3 && atol(tok[2]) > 0) quantum_kb = atol(tok[2]);
        ev("POLICY %s %ld", policy == POLICY_RR ? "RR" : "FCFS", quantum_kb);
        pthread_mutex_unlock(&tbl);
    } else if (!strcmp(tok[0], "SPEED") && n >= 2) {
        double s = atof(tok[1]);
        if (s > 0.05 && s < 1000) {
            pthread_mutex_lock(&tbl);
            speed = s;
            pthread_mutex_unlock(&tbl);
            ev("SPEED %.2f", s);
        }
    } else if (!strcmp(tok[0], "STATUS")) {
        snapshot();
    } else if (!strcmp(tok[0], "QUIT")) {
        stop_flag = 1;
    } else {
        ev("WARN unknown_command %s", tok[0]);
    }
}

/* ----------------------------------------- FIFO / stdin listener threads */
static int read_lines(int fd, char *acc, int *alen, int cap, void (*fn)(char *))
{
    ssize_t got = read(fd, acc + *alen, (size_t)(cap - *alen - 1));
    if (got <= 0) return (int)got;
    *alen += (int)got;
    for (;;) {
        char *nl = memchr(acc, '\n', (size_t)*alen);
        if (!nl) break;
        *nl = '\0';
        fn(acc);
        int used = (int)(nl - acc) + 1;
        memmove(acc, acc + used, (size_t)(*alen - used));
        *alen -= used;
    }
    if (*alen >= cap - 1) *alen = 0;           /* overlong line: drop it */
    return (int)got;
}

static void intake_line(char *line)           /* M2 -> M1 flight record */
{
    char *tok[8];
    int n = split(line, tok, 8);
    if (n >= 1 && (!strcasecmp(tok[0], "HOLD") || !strcasecmp(tok[0], "RESUME") ||
                   !strcasecmp(tok[0], "DIVERT") || !strcasecmp(tok[0], "HOLDALL") ||
                   !strcasecmp(tok[0], "RESUMEALL"))) {
        /* extra feature: M2's Hold / Resume / Divert buttons reach M1 on this same FIFO */
        char cmd[96];
        snprintf(cmd, sizeof cmd, "%s %s", tok[0], n >= 2 ? tok[1] : "");
        handle_command(cmd);
        return;
    }
    if (n >= 5)                                /* id callsign legs priority bandwidth(KB/s) */
        admit(tok[0], tok[1], atoi(tok[2]), atoi(tok[3]), atoi(tok[4]), "fifo");
    else if (n == 3) {                         /* M2 build: id service_time tokens */
        int legs = atoi(tok[1]);
        if (legs < 2) legs = 2;
        if (legs > 32) legs = 32;
        admit(tok[0], tok[0], legs, 2, atoi(tok[2]) * 32, "fifo");
    } else if (n == 2)
        admit(tok[0], tok[0], atoi(tok[1]), 2, 32, "fifo");
    else if (n > 0)
        ev("REJECT %s bad_record", tok[0]);
}

static void retry_line(char *line)            /* M3 -> M1 "flight leg" */
{
    char id[40];
    int leg;
    if (sscanf(line, "%39s %d", id, &leg) == 2) do_retry(id, leg, "m3");
}

static void *listener(void *arg)
{
    int fd = (int)(long)arg;
    void (*fn)(char *) = (fd == fd_flights) ? intake_line : retry_line;
    char acc[512];
    int alen = 0;
    block_signals();
    while (!stop_flag) {
        struct pollfd p = { fd, POLLIN, 0 };
        if (poll(&p, 1, 150) > 0 && (p.revents & POLLIN))
            read_lines(fd, acc, &alen, sizeof acc, fn);
    }
    return NULL;
}

static void cmd_line(char *line) { handle_command(line); }

static void *stdin_thread(void *arg)
{
    (void)arg;
    char acc[512];
    int alen = 0;
    block_signals();
    while (!stop_flag) {
        struct pollfd p = { STDIN_FILENO, POLLIN, 0 };
        int r = poll(&p, 1, 150);
        if (r > 0 && (p.revents & (POLLIN | POLLHUP))) {
            int g = read_lines(STDIN_FILENO, acc, &alen, sizeof acc, cmd_line);
            if (g == 0) { stdin_eof = 1; break; }
        }
    }
    return NULL;
}

/* ------------------------------------------------------------- shutdown */
static int engine_idle(void)
{
    int idle = 1;
    pthread_mutex_lock(&tbl);
    if (rq_n > 0) idle = 0;
    for (int f = 0; f < nfl && idle; f++)
        if (fl[f].used && flight_active(&fl[f])) idle = 0;
    if (watchers_live > 0) idle = 0;
    pthread_mutex_unlock(&tbl);
    return idle;
}

static void remove_partial_files(void)
{
    pthread_mutex_lock(&tbl);
    for (int f = 0; f < nfl; f++) {
        Flight *F = &fl[f];
        if (!F->used) continue;
        int complete = (F->ndone == F->nlegs);
        for (int l = 0; l < F->nlegs; l++)
            if (!complete) unlink(F->legs[l].path);
    }
    pthread_mutex_unlock(&tbl);
}

static void usage(const char *p)
{
    fprintf(stderr,
        "usage: %s [--feed DIR] [--legs DIR] [--policy fcfs|rr] [--quantum KB]\n"
        "          [--speed X] [--exit-idle] [--legtrack PATH]\n", p);
}

int main(int argc, char *argv[])
{
    char self[256];
    ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
    if (sl > 0) { self[sl] = '\0'; char *s = strrchr(self, '/'); if (s) *s = '\0'; }
    else strcpy(self, ".");
    snprintf(legtrack_path, sizeof legtrack_path, "%s/legtrack", self);

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--feed") && i + 1 < argc) snprintf(feed_dir, sizeof feed_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--legs") && i + 1 < argc) snprintf(leg_dir, sizeof leg_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--policy") && i + 1 < argc) policy = (tolower((unsigned char)argv[++i][0]) == 'r') ? POLICY_RR : POLICY_FCFS;
        else if (!strcmp(argv[i], "--quantum") && i + 1 < argc) quantum_kb = atol(argv[++i]);
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) speed = atof(argv[++i]);
        else if (!strcmp(argv[i], "--legtrack") && i + 1 < argc) snprintf(legtrack_path, sizeof legtrack_path, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--exit-idle")) exit_idle = 1;
        else { usage(argv[0]); return 2; }
    }
    const char *env_speed = getenv("ATC_SPEED");
    if (env_speed && atof(env_speed) > 0) speed = atof(env_speed);
    if (quantum_kb < 1) quantum_kb = 4;

    mkdir(feed_dir, 0755);
    mkdir(leg_dir, 0755);
    signal(SIGPIPE, SIG_IGN);                  /* a dead reader must not kill the engine */
    setvbuf(stdout, NULL, _IOLBF, 0);

    sem_init(&track_sem, 0, MAX_PAR);
    for (int i = 0; i < NWS; i++) sem_init(&ws[i].exited, 0, 0);

    struct sigaction sc;
    memset(&sc, 0, sizeof sc);
    sc.sa_handler = on_sigchld;
    sigemptyset(&sc.sa_mask);
    sc.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &sc, NULL);
    struct sigaction si;
    memset(&si, 0, sizeof si);
    si.sa_handler = on_sigint;
    sigemptyset(&si.sa_mask);
    sigaction(SIGINT, &si, NULL);
    sigaction(SIGTERM, &si, NULL);

    /* FIFOs: M1 owns atc_legdone and atc_retry; atc_flights belongs to M2 but
     * is created here too if M2 has not started yet. */
    struct stat sb;
    if (stat(FIFO_FLIGHTS, &sb) != 0) { if (mkfifo(FIFO_FLIGHTS, 0666) == 0) made_flights = 1; }
    if (stat(FIFO_LEGDONE, &sb) != 0) { if (mkfifo(FIFO_LEGDONE, 0666) == 0) made_legdone = 1; }
    if (stat(FIFO_RETRY, &sb) != 0)   { if (mkfifo(FIFO_RETRY, 0666) == 0) made_retry = 1; }
    fd_flights = open(FIFO_FLIGHTS, O_RDWR | O_NONBLOCK);
    fd_legdone = open(FIFO_LEGDONE, O_RDWR | O_NONBLOCK);
    fd_retry   = open(FIFO_RETRY,   O_RDWR | O_NONBLOCK);
    if (fd_flights < 0 || fd_legdone < 0 || fd_retry < 0) {
        perror("open fifo");
        return 1;
    }

    /* sigprocmask while the threads start: they inherit the blocked set, so only
     * the main thread ever runs the SIGCHLD / SIGINT handlers. */
    sigset_t blk, old;
    sigemptyset(&blk);
    sigaddset(&blk, SIGINT);
    sigaddset(&blk, SIGCHLD);
    sigaddset(&blk, SIGTERM);
    sigprocmask(SIG_BLOCK, &blk, &old);
    pthread_t t_disp, t_prog, t_in, t_rt, t_cmd;
    pthread_create(&t_disp, NULL, dispatcher, NULL);
    pthread_create(&t_prog, NULL, progress_reader, NULL);
    pthread_create(&t_in, NULL, listener, (void *)(long)fd_flights);
    pthread_create(&t_rt, NULL, listener, (void *)(long)fd_retry);
    pthread_create(&t_cmd, NULL, stdin_thread, NULL);
    sigprocmask(SIG_SETMASK, &old, NULL);

    ev("READY %d %s %ld %.2f", (int)getpid(), policy == POLICY_RR ? "RR" : "FCFS", quantum_kb, speed);

    long idle_since = 0;
    while (!stop_flag) {
        if (exit_idle && flights_seen > 0 && engine_idle()) {
            if (!idle_since) idle_since = now_ms();
            if (now_ms() - idle_since > 700) break;
        } else {
            idle_since = 0;
        }
        usleep(40000);
    }

    /* ---- clean shutdown: stop children, reap them, delete partial files ---- */
    ev("SHUTDOWN begin");
    stop_flag = 1;
    pthread_mutex_lock(&tbl);
    for (int f = 0; f < nfl; f++) {
        Flight *F = &fl[f];
        if (F->used && F->pgid > 0) {
            killpg(F->pgid, SIGTERM);
            killpg(F->pgid, SIGCONT);
            F->pgid = 0;
        }
        if (F->used && flight_active(F)) F->diverted = 1;   /* watchers must not re-queue */
    }
    pthread_cond_broadcast(&qcv);
    pthread_mutex_unlock(&tbl);

    for (int i = 0; i < 300 && (reaped_total < forks_total || watchers_live > 0); i++) {
        usleep(10000);
        if (i == 200) {                        /* a child ignored SIGTERM: force it */
            pthread_mutex_lock(&tbl);
            for (int f = 0; f < nfl; f++)
                for (int l = 0; l < fl[f].nlegs; l++)
                    if (fl[f].legs[l].pid > 0) kill(fl[f].legs[l].pid, SIGKILL);
            pthread_mutex_unlock(&tbl);
        }
    }
    pthread_join(t_disp, NULL);
    pthread_join(t_prog, NULL);
    pthread_join(t_in, NULL);
    pthread_join(t_rt, NULL);
    pthread_join(t_cmd, NULL);

    remove_partial_files();
    close(fd_flights);
    close(fd_legdone);
    close(fd_retry);
    if (made_legdone) unlink(FIFO_LEGDONE);
    if (made_retry)   unlink(FIFO_RETRY);
    if (made_flights) unlink(FIFO_FLIGHTS);
    sem_destroy(&track_sem);
    ev("SHUTDOWN done %d %d", forks_total, reaped_total);
    return 0;
}
