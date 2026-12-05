#define _DEFAULT_SOURCE
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>

#define NB_GATES 4
#define ROUNDS 500
#define DELAY_US 200 /* fenêtre entre lecture et écriture */

enum
{
    FREE = 0,
    RESERVED = 1,
    UNAVAILABLE = 2
};

static const char *NAMES[NB_GATES] = {"G12", "G15", "G18", "G20"};
static volatile int state[NB_GATES];
static char owner[NB_GATES][16];
static pthread_barrier_t start_barrier;

typedef struct
{
    const char *flight;
    int result;
} arg_t;

/* Volontairement NON protégé : lecture, délai, écriture (TOCTOU) */
static int reserve_unsafe(const char *flight)
{
    for (int i = 0; i < NB_GATES; i++)
    {
        if (state[i] == FREE)
        {                        /* lecture */
            usleep(DELAY_US);    /* fenêtre de course */
            state[i] = RESERVED; /* écriture */
            snprintf(owner[i], sizeof(owner[i]), "%s", flight);
            return i;
        }
    }
    return -1;
}

static void *worker(void *p)
{
    arg_t *a = (arg_t *)p;
    pthread_barrier_wait(&start_barrier); /* départ simultané */
    a->result = reserve_unsafe(a->flight);
    return NULL;
}

static void reset_gates(void)
{
    state[0] = UNAVAILABLE; /* G12 */
    state[1] = FREE;        /* G15 */
    state[2] = FREE;        /* G18 */
    state[3] = UNAVAILABLE; /* G20 */
    for (int i = 0; i < NB_GATES; i++)
    {
        owner[i][0] = '\0';
    }
}

int main(void)
{
    int conflicts = 0;
    struct timespec t_start, t_end;

    pthread_barrier_init(&start_barrier, NULL, 2);
    clock_gettime(CLOCK_MONOTONIC, &t_start);

    for (int r = 0; r < ROUNDS; r++)
    {
        reset_gates();
        arg_t a1 = {"TU701", -1};
        arg_t a2 = {"TU702", -1};
        pthread_t t1, t2;

        pthread_create(&t1, NULL, worker, &a1);
        pthread_create(&t2, NULL, worker, &a2);
        pthread_join(t1, NULL);
        pthread_join(t2, NULL);

        if (a1.result >= 0 && a1.result == a2.result)
        {
            conflicts++;
            if (conflicts <= 3)
            {
                printf("Round %d : CONFLIT, TU701 et TU702 ont tous deux %s (owner final = %s)\n",
                       r, NAMES[a1.result], owner[a1.result]);
            }
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &t_end);
    pthread_barrier_destroy(&start_barrier);

    double elapsed_ms = (t_end.tv_sec - t_start.tv_sec) * 1000.0 +
                        (t_end.tv_nsec - t_start.tv_nsec) / 1e6;

    printf("\n=== Experience A (SANS synchronisation) ===\n");
    printf("Rounds : %d | Double allocations : %d (%.1f %%) | Duree : %.1f ms\n",
           ROUNDS, conflicts, 100.0 * conflicts / ROUNDS, elapsed_ms);

    return 0;
}