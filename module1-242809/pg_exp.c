/* pg_exp.c - Extra feature experiment, Member 1 part.
 *
 *   x = legs (children) per flight (4..64)
 *   y = time to hold the whole flight (ms)
 *
 * killpg      : one killpg(pgid, SIGSTOP) call to the flight's process group
 * one by one  : kill(pid, SIGSTOP) in a loop, one call per child
 *
 * "Held" means every child was seen stopped (waitpid WUNTRACED), so the clock
 * stops when the last child is really stopped, not when the signal was sent.
 * The medians of REPEAT runs are reported (a laptop scheduler gives odd outliers).
 * A second column pair gives the time the signalling calls alone took: one
 * killpg call against N kill calls. The children are real processes that sleep
 * like a legtrack child would. */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define REPEAT 15

static double ms_between(struct timespec a, struct timespec b)
{
    return (b.tv_sec - a.tv_sec) * 1000.0 + (b.tv_nsec - a.tv_nsec) / 1e6;
}

static int cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double *v, int n)
{
    qsort(v, (size_t)n, sizeof *v, cmp);
    return v[n / 2];
}

/* returns the time until every child is seen stopped; *send_ms = time the
 * signalling calls themselves took */
static double hold_once(int n, int use_killpg, double *send_ms)
{
    pid_t kids[64], pgid = 0;
    for (int i = 0; i < n; i++) {
        pid_t p = fork();
        if (p == 0) {
            setpgid(0, pgid ? pgid : 0);
            for (;;) pause();
        }
        if (i == 0) pgid = p;
        setpgid(p, pgid);
        kids[i] = p;
    }
    usleep(10000);                               /* let them reach pause() */

    struct timespec t0, t1, ts;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (use_killpg) {
        killpg(pgid, SIGSTOP);
    } else {
        for (int i = 0; i < n; i++) kill(kids[i], SIGSTOP);
    }
    clock_gettime(CLOCK_MONOTONIC, &ts);
    *send_ms = ms_between(t0, ts);
    for (int i = 0; i < n; i++) {
        int st;
        waitpid(kids[i], &st, WUNTRACED);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);

    killpg(pgid, SIGCONT);
    killpg(pgid, SIGKILL);
    for (int i = 0; i < n; i++) waitpid(kids[i], NULL, 0);
    return ms_between(t0, t1);
}

int main(void)
{
    FILE *fp = fopen("../graphs/extra_pgroup_results.csv", "w");
    if (!fp) fp = fopen("extra_pgroup_results.csv", "w");
    if (!fp) { perror("csv"); return 1; }
    fprintf(fp, "legs,killpg_ms,one_by_one_ms,killpg_send_ms,one_by_one_send_ms\n");
    for (int n = 4; n <= 64; n += 4) {
        double a[REPEAT], b[REPEAT], as[REPEAT], bs[REPEAT];
        for (int r = 0; r < REPEAT; r++) {
            a[r] = hold_once(n, 1, &as[r]);
            b[r] = hold_once(n, 0, &bs[r]);
        }
        double ma = median(a, REPEAT), mb = median(b, REPEAT);
        double msa = median(as, REPEAT), msb = median(bs, REPEAT);
        fprintf(fp, "%d,%.3f,%.3f,%.4f,%.4f\n", n, ma, mb, msa, msb);
        printf("legs=%2d  held: killpg=%6.3f one-by-one=%6.3f ms | signal calls: killpg=%7.4f one-by-one=%7.4f ms\n",
               n, ma, mb, msa, msb);
    }
    fclose(fp);
    return 0;
}
