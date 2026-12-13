
#include <stdio.h>

#include <stdlib.h>

#include <string.h>



#define NGAPS  30

#define MINLEN 10

#define TRIALS 20

#define MAXREQ 100



typedef struct { int start, len; } block_t;



static block_t init_gaps[NGAPS];

static block_t blocks[NGAPS];

static int nb;

static int reqs[MAXREQ];



static void remove_block(int i) {

    memmove(&blocks[i], &blocks[i + 1], (nb - i - 1) * sizeof(block_t));

    nb--;

}



static int alloc_slot(int need, int best) {

    int pick = -1;

    for (int i = 0; i < nb; i++) {

        if (blocks[i].len < need) continue;

        if (!best) { pick = i; break; }

        if (pick < 0 || blocks[i].len < blocks[pick].len) pick = i;

    }

    if (pick < 0) return -1;

    int start = blocks[pick].start;

    blocks[pick].start += need;

    blocks[pick].len -= need;

    if (blocks[pick].len == 0) remove_block(pick);

    return start;

}




static void gen(unsigned seed) {

    srand(seed);

    int t = 0;

    for (int i = 0; i < NGAPS; i++) {

        init_gaps[i].start = t;

        init_gaps[i].len = 10 + rand() % 111;

        t += init_gaps[i].len + 5 + rand() % 30;

    }

    for (int i = 0; i < MAXREQ; i++)

        reqs[i] = 10 + 5 * (rand() % 7);

}



static void run(int n, int best, int *wasted, int *rejected) {

    memcpy(blocks, init_gaps, sizeof init_gaps);

    nb = NGAPS;

    int rej = 0;

    for (int i = 0; i < n; i++)

        if (alloc_slot(reqs[i], best) < 0) rej++;

    int w = 0;

    for (int i = 0; i < nb; i++)

        if (blocks[i].len < MINLEN) w += blocks[i].len;

    *wasted = w;

    *rejected = rej;

}



int main(void) {

    printf("requests,ff_wasted,bf_wasted,ff_rejected,bf_rejected\n");

    for (int n = 10; n <= 100; n += 10) {

        double fw = 0, bw = 0, fr = 0, br = 0;

        for (int t = 0; t < TRIALS; t++) {

            gen(1000 + t);

            int w, r;

      run(n, 0, &w, &r); fw += w; fr += r;
            run(n, 1, &w, &r); bw += w; br += r;
        }
        printf("%d,%.2f,%.2f,%.2f,%.2f\n", n,
               fw / TRIALS, bw / TRIALS, fr / TRIALS, br / TRIALS);
    }
    return 0;
}
