/* atc_m1.h - shared constants for Module 1 (Radar Tracking Engine).
 * Used by radar_engine.c, legtrack.c, sched_sim.c and the test helpers, so the
 * real engine and the scheduling experiment use the same policy code. */
#ifndef ATC_M1_H
#define ATC_M1_H

#include <time.h>

#define FIFO_FLIGHTS "/tmp/atc_flights"   /* M2 -> M1 : admitted flight       */
#define FIFO_LEGDONE "/tmp/atc_legdone"   /* M1 -> M3 : finished leg          */
#define FIFO_RETRY   "/tmp/atc_retry"     /* M3 -> M1 : bad leg, re-track     */
#define FIFO_CLEARED "/tmp/atc_cleared"   /* M3 -> M2 : only used by the stub */

#define LEG_DIR_DEFAULT  "/tmp/atc_legs"
#define FEED_DIR_DEFAULT "radar_feed"

#define REC_SIZE      64                  /* one radar record, bytes          */
#define RECS_PER_LEG  256                 /* records in one route leg         */
#define LEG_BYTES     (REC_SIZE * RECS_PER_LEG)   /* 16 KB per leg            */

#define MAX_PAR       4                   /* M5: max parallel radar tracks    */
#define MAX_FLIGHTS   32
#define MAX_LEGS      64
#define MAX_ATTEMPTS  3                   /* re-queues before a leg is given up */

enum { POLICY_FCFS = 0, POLICY_RR = 1 };

/* M6: how many bytes the next legtrack child may copy.
 * FCFS lets a leg run to completion; Round Robin cuts it at a fixed quantum
 * and the leg goes to the back of the ready queue. */
static inline long slice_bytes(int policy, long remaining, long quantum)
{
    if (policy == POLICY_RR && quantum > 0 && remaining > quantum)
        return quantum;
    return remaining;
}

static inline long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)(t.tv_sec * 1000L + t.tv_nsec / 1000000L);
}

#endif
