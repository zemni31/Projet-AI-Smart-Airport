/*
 * Mesure de latence aller-retour (message -> ACK) a debit impose.
 * Usage : ./bench <msg_par_seconde> <nb_messages> [taille_padding]
 * Ajoute une ligne a latency.csv : rate,count,pad,avg_ms,p95_ms,max_ms,failures
 */
#define _GNU_SOURCE
#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
    int rate  = argc > 1 ? atoi(argv[1]) : 100;
    int count = argc > 2 ? atoi(argv[2]) : 1000;
    int pad   = argc > 3 ? atoi(argv[3]) : 0;

    if (rate <= 0 || count <= 0 || pad < 0 || pad > 300) {
        fprintf(stderr, "usage: %s <rate> <count> [pad<=300]\n", argv[0]);
        return 1;
    }

    node_t n;
    node_init(&n, "BENCH", "BENCH", env_or("HOST_BENCH", "127.0.0.1"), PORT_BENCH);

    double *rtt = malloc(sizeof(double) * (size_t)count);
    if (!rtt) return 1;

    char padstr[301];
    memset(padstr, 'x', (size_t)pad);
    padstr[pad] = '\0';

    int ok = 0, fail = 0;
    long period_ns = 1000000000L / rate;
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);

    for (int i = 0; i < count; i++) {
        char pl[400];
        snprintf(pl, sizeof pl, "{\"seq\":%d,\"pad\":\"%s\"}", i, padstr);
        message_t m;
        msg_init(&m, "QUEUE_ALERT", "BENCH", pl);

        if (send_msg(&n, &m) == 0)
            rtt[ok++] = n.last_rtt_ms;
        else
            fail++;

        next.tv_nsec += period_ns;
        while (next.tv_nsec >= 1000000000L) {
            next.tv_nsec -= 1000000000L;
            next.tv_sec++;
        }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
    }

    if (ok == 0) {
        fprintf(stderr, "aucun message acquitte\n");
        free(rtt);
        return 1;
    }

    qsort(rtt, (size_t)ok, sizeof(double), cmp_double);
    double sum = 0.0;
    for (int i = 0; i < ok; i++) sum += rtt[i];

    double avg = sum / ok;
    int p95_idx = (int)(ok * 0.95);
    if (p95_idx >= ok) p95_idx = ok - 1;
    double p95 = rtt[p95_idx];
    double mx  = rtt[ok - 1];

    printf("debit=%4d msg/s | n=%4d | pad=%3d | RTT moy=%.3f ms (aller~=%.3f ms) | p95=%.3f ms | max=%.3f ms | echecs=%d\n",
           rate, count, pad, avg, avg / 2.0, p95, mx, fail);

    FILE *f = fopen("latency.csv", "a+");
    if (f) {
        fseek(f, 0, SEEK_END);
        if (ftell(f) == 0)
            fprintf(f, "rate,count,pad,avg_ms,p95_ms,max_ms,failures\n");
        fprintf(f, "%d,%d,%d,%.4f,%.4f,%.4f,%d\n", rate, count, pad, avg, p95, mx, fail);
        fclose(f);
    }

    free(rtt);
    return 0;
}