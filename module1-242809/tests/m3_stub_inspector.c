/* m3_stub_inspector.c - TEST DOUBLE for Member 3, used only to test M1.
 *
 * It plays the other end of /tmp/atc_legdone and /tmp/atc_retry so that M1 can
 * be tested before M3's real inspector exists. It is NOT part of Module 3.
 *
 *   - reads "flight leg path expected_sha [nlegs]" from /tmp/atc_legdone
 *   - fork + exec sha256sum <path>, reads the hash through a pipe, waitpid
 *   - bad hash  -> writes "flight leg" on /tmp/atc_retry (M1 re-tracks)
 *   - all legs good -> merges them in order, compares with the original feed,
 *                      writes "flight CLEARED" on /tmp/atc_cleared if it exists
 *
 *   --corrupt N     flip one byte of leg N the first time it is checked
 *   --records DIR   where merged flight records go (default records)
 *   --feed DIR      mock radar feed folder (default radar_feed)
 *   --exit-after N  leave after N flights were merged */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../atc_m1.h"
#include "../sha256.h"

#define MAXF 16
static struct { char id[32]; int n; char path[MAX_LEGS][256]; char ok[MAX_LEGS]; int merged; } fx[MAXF];
static int nfx;
static volatile sig_atomic_t quit;
static int corrupt_leg = -1, corrupted, exit_after = -1, merged_count;
static char rec_dir[200] = "records", feed_dir[200] = "radar_feed";

static void on_sig(int s) { (void)s; quit = 1; }

static int hash_with_sha256sum(const char *path, char hex[65])
{
    int pfd[2];
    if (pipe(pfd) < 0) return -1;
    pid_t p = fork();
    if (p == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[0]);
        close(pfd[1]);
        execlp("sha256sum", "sha256sum", path, (char *)NULL);
        _exit(127);
    }
    close(pfd[1]);
    char buf[256] = {0};
    ssize_t n = read(pfd[0], buf, sizeof buf - 1);
    close(pfd[0]);
    int st;
    waitpid(p, &st, 0);
    if (n < 64 || !WIFEXITED(st) || WEXITSTATUS(st) != 0) return -1;
    memcpy(hex, buf, 64);
    hex[64] = '\0';
    return 0;
}

static void flip_byte(const char *path)
{
    int fd = open(path, O_RDWR);
    if (fd < 0) return;
    char c;
    if (pread(fd, &c, 1, 100) == 1) {
        c ^= 0x01;
        if (pwrite(fd, &c, 1, 100) != 1) perror("pwrite");
    }
    close(fd);
}

static void send_line(const char *fifo, const char *msg)
{
    int fd = open(fifo, O_WRONLY | O_NONBLOCK);
    if (fd < 0) return;
    if (write(fd, msg, strlen(msg)) < 0) perror("stub write");
    close(fd);
}

static void try_merge(int i)
{
    char out[300], mhex[65], ohex[65], feed[300];
    mkdir(rec_dir, 0755);
    snprintf(out, sizeof out, "%s/%s.rec", rec_dir, fx[i].id);
    FILE *o = fopen(out, "wb");
    if (!o) return;
    sha256_ctx c;
    sha256_init(&c);
    for (int l = 0; l < fx[i].n; l++) {
        FILE *in = fopen(fx[i].path[l], "rb");
        if (!in) { fclose(o); return; }
        char b[4096];
        size_t k;
        while ((k = fread(b, 1, sizeof b, in)) > 0) { fwrite(b, 1, k, o); sha256_update(&c, b, k); }
        fclose(in);
    }
    fclose(o);
    uint8_t d[32];
    sha256_final(&c, d);
    sha256_to_hex(d, mhex);
    snprintf(feed, sizeof feed, "%s/%s.feed", feed_dir, fx[i].id);
    struct stat sb;
    stat(feed, &sb);
    int same = (sha256_file_range(feed, 0, sb.st_size, ohex) == 0 && strcmp(ohex, mhex) == 0);
    printf("STUB MERGED %s %s %s\n", fx[i].id, mhex, same ? "MATCH_ORIGINAL" : "DIFFERENT");
    fflush(stdout);
    fx[i].merged = 1;
    merged_count++;
    char msg[64];
    snprintf(msg, sizeof msg, "%s %s\n", fx[i].id, same ? "CLEARED" : "REJECTED");
    send_line(FIFO_CLEARED, msg);
}

static void handle(char *line)
{
    char id[32], path[256], sha[80];
    int leg, nl = 0;
    int got = sscanf(line, "%31s %d %255s %79s %d", id, &leg, path, sha, &nl);
    if (got < 4 || leg < 0 || leg >= MAX_LEGS) return;
    int i;
    for (i = 0; i < nfx; i++) if (!strcmp(fx[i].id, id)) break;
    if (i == nfx) {
        if (nfx == MAXF) return;
        memset(&fx[nfx], 0, sizeof fx[nfx]);
        snprintf(fx[nfx].id, sizeof fx[nfx].id, "%s", id);
        nfx++;
    }
    if (got >= 5) fx[i].n = nl;
    snprintf(fx[i].path[leg], sizeof fx[i].path[leg], "%s", path);
    if (leg == corrupt_leg && !corrupted) { flip_byte(path); corrupted = 1; }

    char hex[65];
    if (hash_with_sha256sum(path, hex) == 0 && strcmp(hex, sha) == 0) {
        fx[i].ok[leg] = 1;
        printf("STUB LEG_OK %s %d\n", id, leg);
    } else {
        fx[i].ok[leg] = 0;
        printf("STUB LEG_BAD %s %d\n", id, leg);
        char msg[64];
        snprintf(msg, sizeof msg, "%s %d\n", id, leg);
        send_line(FIFO_RETRY, msg);
    }
    fflush(stdout);
    int all = fx[i].n > 0;
    for (int l = 0; l < fx[i].n && all; l++) if (!fx[i].ok[l]) all = 0;
    if (all && !fx[i].merged) try_merge(i);
}

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--corrupt") && i + 1 < argc) corrupt_leg = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--records") && i + 1 < argc) snprintf(rec_dir, sizeof rec_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--feed") && i + 1 < argc) snprintf(feed_dir, sizeof feed_dir, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--exit-after") && i + 1 < argc) exit_after = atoi(argv[++i]);
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);

    int fd = -1;
    for (int t = 0; t < 100 && fd < 0 && !quit; t++) {
        fd = open(FIFO_LEGDONE, O_RDWR | O_NONBLOCK);
        if (fd < 0) usleep(100000);
    }
    if (fd < 0) { fprintf(stderr, "stub: %s not found\n", FIFO_LEGDONE); return 1; }
    printf("STUB READY\n");
    fflush(stdout);

    char acc[1024];
    int alen = 0;
    while (!quit && (exit_after < 0 || merged_count < exit_after)) {
        struct pollfd p = { fd, POLLIN, 0 };
        if (poll(&p, 1, 200) <= 0) continue;
        ssize_t g = read(fd, acc + alen, sizeof acc - (size_t)alen - 1);
        if (g <= 0) continue;
        alen += (int)g;
        char *nl;
        while ((nl = memchr(acc, '\n', (size_t)alen)) != NULL) {
            *nl = '\0';
            handle(acc);
            int used = (int)(nl - acc) + 1;
            memmove(acc, acc + used, (size_t)(alen - used));
            alen -= used;
        }
    }
    close(fd);
    return 0;
}
