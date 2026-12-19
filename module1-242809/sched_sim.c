/* sched_sim.c - M6 experiment for Module 1: FCFS vs Round Robin dispatching of legs.
 *
 *   x = legs per flight (2..32)      y = average leg waiting time (ms)
 *
 * The model uses the same constants and the same slice_bytes() rule as the real
 * engine (atc_m1.h): MAX_PAR parallel radar tracks, one ready queue, a leg is
 * cut into slices of quantum bytes under Round Robin and goes to the back of the
 * queue. Waiting time of a leg = finish time - queue time - its own copy time.
 * Each slice costs one fork+exec; that cost is measured on this machine first
 * and added to every slice, so Round Robin pays for its extra children.
 * A second column pair records the time until a leg first runs (response time),
 * where Round Robin is expected to win. Leg sizes are random (4..16 KB) with a fixed seed so the run can be repeated. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "atc_m1.h"

#define TRIALS 40
#define RATE_KBPS 16.0            /* per-track copy rate used in the demo     */
#define QUANTUM_KB 4

static double spawn_cost_ms(void)
{
    const int N = 200;
    long t0 = now_ms();
    for (int i = 0; i < N; i++) {
        pid_t p = fork();
        if (p == 0) { execl("/bin/true", "true", (char *)NULL); _exit(127); }
        waitpid(p, NULL, 0);
    }
    return (double)(now_ms() - t0) / N;
}

typedef struct { double remain_b, total_b, ready_at, finish, first; int started; } SLeg;

static double run(int policy, int n, const long *size, double spawn_ms, double *resp)
{
    SLeg L[64];
    double free_at[MAX_PAR] = {0};
    int queue[4096], head = 0, tail = 0;
    double rate_bps = RATE_KBPS * 1024.0;
    for (int i = 0; i < n; i++) {
        L[i].remain_b = L[i].total_b = (double)size[i];
        L[i].ready_at = 0;
        L[i].finish = 0;
        L[i].first = 0;
        L[i].started = 0;
        queue[tail++] = i;
    }
    int left = n;
    while (left > 0) {
        int s = 0;                                   /* earliest free track */
        for (int k = 1; k < MAX_PAR; k++) if (free_at[k] < free_at[s]) s = k;
        int i = queue[head++];
        double start = free_at[s] > L[i].ready_at ? free_at[s] : L[i].ready_at;
        long sl = slice_bytes(policy, (long)L[i].remain_b, QUANTUM_KB * 1024L);
        double dur = (double)sl / rate_bps * 1000.0 + spawn_ms;
        if (!L[i].started) { L[i].started = 1; L[i].first = start; }
        free_at[s] = start + dur;
        L[i].remain_b -= (double)sl;
        L[i].ready_at = free_at[s];
        if (L[i].remain_b <= 0) { L[i].finish = free_at[s]; left--; }
        else queue[tail++] = i;
    }
    double w = 0, r = 0;
    for (int i = 0; i < n; i++) {
        w += L[i].finish - L[i].total_b / rate_bps * 1000.0;   /* waiting time        */
        r += L[i].first;                                         /* time until 1st byte */
    }
    *resp = r / n;
    return w / n;
}

int main(void)
{
    double spawn = spawn_cost_ms();
    printf("measured fork+exec cost: %.3f ms per slice\n", spawn);
    FILE *fp = fopen("../graphs/m6_m1_results.csv", "w");
    if (!fp) fp = fopen("m6_m1_results.csv", "w");
    if (!fp) { perror("csv"); return 1; }
    fprintf(fp, "legs,fcfs_wait_ms,rr_wait_ms,fcfs_first_ms,rr_first_ms\n");
    srand(325);
    for (int n = 2; n <= 32; n += 2) {
        double f = 0, r = 0, fr = 0, rr = 0;
        for (int t = 0; t < TRIALS; t++) {
            long size[64];
            double a, b;
            for (int i = 0; i < n; i++) size[i] = (4 + rand() % 13) * 1024L;   /* 4..16 KB */
            f += run(POLICY_FCFS, n, size, spawn, &a); fr += a;
            r += run(POLICY_RR, n, size, spawn, &b);   rr += b;
        }
        f /= TRIALS; r /= TRIALS; fr /= TRIALS; rr /= TRIALS;
        fprintf(fp, "%d,%.2f,%.2f,%.2f,%.2f\n", n, f, r, fr, rr);
        printf("legs=%2d  wait FCFS=%8.2f RR(q=%dKB)=%8.2f ms | first run FCFS=%8.2f RR=%8.2f ms\n",
               n, f, QUANTUM_KB, r, fr, rr);
    }
    fclose(fp);
    return 0;
}
