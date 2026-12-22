#include <stdio.h>
#include <stdlib.h>

#define NREF 4000
#define HOT 6
#define COLD 96

static int refs[NREF];

static void make_refs(void) {
    srand(42);
    int cold = 0;
    for (int i = 0; i < NREF; i++) {
        if (i % 3 != 0) refs[i] = rand() % HOT;
        else { refs[i] = HOT + (cold % COLD); cold++; }
    }
}

static int sim(int frames, int lru) {
    int page[16], stamp[16], used = 0, faults = 0;
    for (int t = 0; t < NREF; t++) {
        int p = refs[t], hit = -1;
        for (int i = 0; i < used; i++) if (page[i] == p) hit = i;
        if (hit >= 0) { if (lru) stamp[hit] = t; continue; }
        faults++;
        if (used < frames) { page[used] = p; stamp[used] = t; used++; }
        else {
            int v = 0;
            for (int i = 1; i < used; i++) if (stamp[i] < stamp[v]) v = i;
            page[v] = p; stamp[v] = t;
        }
    }
    return faults;
}

int main(void) {
    make_refs();
    FILE *fp = fopen("buffer_results.csv", "w");
    if (!fp) { perror("fopen"); return 1; }
   fprintf(fp, "frames,fifo_faults,lru_faults\n");
    for (int f = 2; f <= 16; f++) {
        int a = sim(f, 0), b = sim(f, 1);
        fprintf(fp, "%d,%d,%d\n", f, a, b);
        printf("frames %2d | FIFO %4d | LRU %4d\n", f, a, b);
    }
    fclose(fp);
    return 0;
}
