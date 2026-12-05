#define _DEFAULT_SOURCE
#include <stdio.h>
#include <pthread.h>
#include <time.h>
#include "gates.h"

#define ROUNDS 500

static pthread_barrier_t start_barrier;

typedef struct
{
    const char *flight;
    int result;
} arg_t;

static void *worker(void *p)
{
    arg_t *a = (arg_t *)p;
    pthread_barrier_wait(&start_barrier); /* départ simultané */
    a->result = reserve_gate(a->flight);
    return NULL;
}

int main(void)
{
    int conflicts = 0, to_g18 = 0, errors = 0;
    struct timespec t_start, t_end;

    /* On initialise une fois pour récupérer les indices fixes */
    gates_init();
    int id_g12 = gate_id_from_name("G12");
    int id_g15 = gate_id_from_name("G15");
    int id_g18 = gate_id_from_name("G18");
    int id_g20 = gate_id_from_name("G20");
    gates_destroy();

    pthread_barrier_init(&start_barrier, NULL, 2);
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    for (int r = 0; r < ROUNDS; r++)
    {
        gates_init();
        gate_set_unavailable(id_g12);
        gate_set_unavailable(id_g20);

        arg_t a1 = {"TU701", -1};
        arg_t a2 = {"TU702", -1};
        pthread_t t1, t2;

        pthread_create(&t1, NULL, worker, &a1);
        pthread_create(&t2, NULL, worker, &a2);
        pthread_join(t1, NULL);
        pthread_join(t2, NULL);

        if (a1.result < 0 || a2.result < 0)
        {
            errors++;
        }
        else if (a1.result == a2.result)
        {
            conflicts++;
        }
        else
        {
            if ((a1.result == id_g15 && a2.result == id_g18) ||
                (a1.result == id_g18 && a2.result == id_g15))
            {
                to_g18++;
            }
            if (r < 3)
            {
                printf("Round %d : OK, TU701 -> %s, TU702 -> %s\n",
                       r, gate_name(a1.result), gate_name(a2.result));
            }
        }

        gates_destroy();
    }

    clock_gettime(CLOCK_MONOTONIC, &t_end);
    pthread_barrier_destroy(&start_barrier);

    double ms = (t_end.tv_sec - t_start.tv_sec) * 1000.0 +
                (t_end.tv_nsec - t_start.tv_nsec) / 1e6;

    printf("\n=== Experience B (AVEC synchronisation) ===\n");
    printf("Rounds : %d | Double allocations : %d (%.1f %%) | Erreurs : %d\n",
           ROUNDS, conflicts, 100.0 * conflicts / ROUNDS, errors);
    printf("Attribution valide (G15 + G18) : %d/%d | Duree : %.1f ms\n",
           to_g18, ROUNDS, ms);

    return (conflicts == 0 && errors == 0 && to_g18 == ROUNDS) ? 0 : 1;
}