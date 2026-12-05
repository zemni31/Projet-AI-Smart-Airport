#define _DEFAULT_SOURCE
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include "gates.h"

#define ROUNDS 500

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void *releaser(void *arg)
{
    int g = *(int *)arg;
    usleep(50000); /* libère la porte après 50 ms */
    release_gate(g);
    return NULL;
}

typedef struct
{
    int target;
    int fallback;
    const char *flight;
    int rc;
} disp_arg_t;

static pthread_barrier_t disp_barrier;

static void *displacer(void *arg)
{
    disp_arg_t *d = (disp_arg_t *)arg;
    pthread_barrier_wait(&disp_barrier);
    d->rc = displace_gate(d->target, d->fallback, d->flight);
    return NULL;
}

int main(void)
{
    int inv_violations = 0;

    gates_init();
    int id_g12 = gate_id_from_name("G12");
    int id_g15 = gate_id_from_name("G15");
    int id_g18 = gate_id_from_name("G18");
    int id_g20 = gate_id_from_name("G20");

    gate_set_unavailable(id_g12);
    gate_set_unavailable(id_g20);

    int g1 = reserve_gate("TU701");
    int g2 = reserve_gate("TU702");
    printf("TU701 -> %s, TU702 -> %s (plus aucune porte libre)\n",
           gate_name(g1), gate_name(g2));
    if (!gates_check_invariant())
        inv_violations++;

    /* Cas 1 : refus après délai maximal */
    double t0 = now_ms();
    int r = reserve_gate_timed("TU703", 100);
    printf("Cas 1 : TU703 timeout 100 ms -> %s apres %.1f ms (attendu NONE ~100 ms)\n",
           gate_name(r), now_ms() - t0);
    if (!gates_check_invariant())
        inv_violations++;

    /* Cas 2 : refus immédiat */
    t0 = now_ms();
    r = reserve_gate_timed("TU703", 0);
    printf("Cas 2 : TU703 timeout 0 ms -> %s apres %.1f ms (attendu NONE ~0 ms)\n",
           gate_name(r), now_ms() - t0);
    if (!gates_check_invariant())
        inv_violations++;

    /* Cas 3 : une porte se libère pendant l'attente */
    pthread_t th;
    pthread_create(&th, NULL, releaser, &g1);
    t0 = now_ms();
    r = reserve_gate_timed("TU704", 200);
    printf("Cas 3 : TU704 timeout 200 ms -> %s apres %.1f ms (attendu %s ~50 ms)\n",
           gate_name(r), now_ms() - t0, gate_name(g1));
    pthread_join(th, NULL);
    if (!gates_check_invariant())
        inv_violations++;

    gates_destroy();

    /* Cas 4 : 500 rounds de déplacements croisés simultanés (G18->G15 et G15->G18) */
    int ok_pairs = 0;
    int case4_violations = 0;
    t0 = now_ms();

    for (int round = 0; round < ROUNDS; round++)
    {
        gates_init();
        gate_set_unavailable(id_g12);
        reserve_specific_gate(id_g18, "TU702"); /* G18 occupée, G15 et G20 libres */

        pthread_barrier_init(&disp_barrier, NULL, 2);
        disp_arg_t d1 = {id_g18, id_g15, "TU701", -1};
        disp_arg_t d2 = {id_g15, id_g18, "TU705", -1};
        pthread_t td1, td2;
        pthread_create(&td1, NULL, displacer, &d1);
        pthread_create(&td2, NULL, displacer, &d2);
        pthread_join(td1, NULL);
        pthread_join(td2, NULL);
        pthread_barrier_destroy(&disp_barrier);

        if (d1.rc == 0 && d2.rc == -1)
            ok_pairs++;
        if (!gates_check_invariant())
            case4_violations++;

        gates_destroy();
    }

    printf("Cas 4 : %d rounds displace croises | (0,-1) : %d/%d | Violations invariant : %d | Duree : %.1f ms\n",
           ROUNDS, ok_pairs, ROUNDS, case4_violations, now_ms() - t0);
    printf("Invariant global (Cas 1-4) : %d violation(s)\n",
           inv_violations + case4_violations);

    return 0;
}