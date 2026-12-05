#define _DEFAULT_SOURCE
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <unistd.h>
#include <time.h>

#define NB_BUSES 5
#define NB_GROUPS 12
#define TRIP_US 20000 /* durée d'un trajet : 20 ms */

static sem_t buses;
static pthread_barrier_t start_barrier;
static atomic_int in_use = 0;     /* bus actuellement en service */
static atomic_int max_in_use = 0; /* maximum observé */
static atomic_int violations = 0; /* passages où in_use > NB_BUSES */
static int use_sem = 1;

static void bus_acquire(void)
{
    while (sem_wait(&buses) == -1 && errno == EINTR)
    {
    }
}

static void bus_release(void)
{
    sem_post(&buses);
}

static void *group(void *arg)
{
    (void)arg;
    pthread_barrier_wait(&start_barrier);

    if (use_sem)
    {
        bus_acquire();
    }

    int cur = atomic_fetch_add(&in_use, 1) + 1;
    int prev = atomic_load(&max_in_use);
    while (cur > prev &&
           !atomic_compare_exchange_weak(&max_in_use, &prev, cur))
    {
    }

    if (cur > NB_BUSES)
    {
        atomic_fetch_add(&violations, 1);
    }

    usleep(TRIP_US); /* trajet du bus */

    atomic_fetch_sub(&in_use, 1);

    if (use_sem)
    {
        bus_release();
    }
    return NULL;
}

int main(int argc, char **argv)
{
    use_sem = !(argc > 1 && strcmp(argv[1], "sans") == 0);

    sem_init(&buses, 0, NB_BUSES);
    pthread_barrier_init(&start_barrier, NULL, NB_GROUPS);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    pthread_t th[NB_GROUPS];
    for (int i = 0; i < NB_GROUPS; i++)
    {
        pthread_create(&th[i], NULL, group, NULL);
    }
    for (int i = 0; i < NB_GROUPS; i++)
    {
        pthread_join(th[i], NULL);
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 +
                (t1.tv_nsec - t0.tv_nsec) / 1e6;

    printf("=== Bus : %s semaphore ===\n", use_sem ? "AVEC" : "SANS");
    printf("Groupes : %d | Bus : %d | Max simultane : %d | Depassements : %d | Duree : %.1f ms\n",
           NB_GROUPS, NB_BUSES, atomic_load(&max_in_use), atomic_load(&violations), ms);

    pthread_barrier_destroy(&start_barrier);
    sem_destroy(&buses);

    return (use_sem && atomic_load(&violations) != 0) ? 1 : 0;
}