#define _DEFAULT_SOURCE
#include "gates.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sched.h>
#include <time.h>
#ifdef RACE_DELAY_US
#include <unistd.h>
#endif

static const char *GATE_NAMES[NB_GATES] = {"G12", "G15", "G18", "G20"};
static gate_t gates[NB_GATES];

/* Sémaphore compteur = nombre de portes actuellement libres */
static sem_t free_gates;

void gates_init(void)
{
    for (int i = 0; i < NB_GATES; i++)
    {
        gates[i].name = GATE_NAMES[i];
        gates[i].state = GATE_FREE;
        gates[i].flight[0] = '\0';
        pthread_mutex_init(&gates[i].lock, NULL);
    }
    sem_init(&free_gates, 0, NB_GATES);
}

void gates_destroy(void)
{
    for (int i = 0; i < NB_GATES; i++)
    {
        pthread_mutex_destroy(&gates[i].lock);
    }
    sem_destroy(&free_gates);
}

const char *gate_name(int gate_id)
{
    if (gate_id < 0 || gate_id >= NB_GATES)
    {
        return "NONE";
    }
    return gates[gate_id].name;
}

int gate_id_from_name(const char *name)
{
    if (name == NULL)
    {
        return -1;
    }
    for (int i = 0; i < NB_GATES; i++)
    {
        if (strcmp(gates[i].name, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

/* Cherche une porte FREE (ordre fixe) ; appelée seulement après avoir obtenu un jeton */
static int claim_free_gate(const char *flight_id)
{
    for (;;)
    {
        for (int i = 0; i < NB_GATES; i++)
        {
            pthread_mutex_lock(&gates[i].lock);
            if (gates[i].state == GATE_FREE)
            {
#ifdef RACE_DELAY_US
                usleep(RACE_DELAY_US);
#endif
                gates[i].state = GATE_RESERVED;
                snprintf(gates[i].flight, FLIGHT_ID_LEN, "%s", flight_id);
                pthread_mutex_unlock(&gates[i].lock);
                return i;
            }
            pthread_mutex_unlock(&gates[i].lock);
        }
        sched_yield();
    }
}

int reserve_gate(const char *flight_id)
{
    if (flight_id == NULL)
    {
        return -1;
    }
    while (sem_wait(&free_gates) == -1)
    {
        if (errno != EINTR)
        {
            return -1;
        }
    }
    return claim_free_gate(flight_id);
}

int reserve_gate_timed(const char *flight_id, int timeout_ms)
{
    if (flight_id == NULL)
    {
        return -1;
    }

    if (timeout_ms <= 0)
    {
        /* Refus immédiat si aucune porte libre */
        while (sem_trywait(&free_gates) == -1)
        {
            if (errno != EINTR)
            {
                return -1;
            }
        }
        return claim_free_gate(flight_id);
    }

    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline); /* sem_timedwait exige CLOCK_REALTIME */
    deadline.tv_sec += timeout_ms / 1000;
    deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L)
    {
        deadline.tv_sec++;
        deadline.tv_nsec -= 1000000000L;
    }

    while (sem_timedwait(&free_gates, &deadline) == -1)
    {
        if (errno == EINTR)
        {
            continue;
        }
        return -1; /* ETIMEDOUT : délai dépassé */
    }
    return claim_free_gate(flight_id);
}

int reserve_specific_gate(int gate_id, const char *flight_id)
{
    if (flight_id == NULL || gate_id < 0 || gate_id >= NB_GATES)
    {
        return -1;
    }

    while (sem_trywait(&free_gates) == -1)
    {
        if (errno != EINTR)
        {
            return -1;
        }
    }

    pthread_mutex_lock(&gates[gate_id].lock);
    if (gates[gate_id].state == GATE_FREE)
    {
        gates[gate_id].state = GATE_RESERVED;
        snprintf(gates[gate_id].flight, FLIGHT_ID_LEN, "%s", flight_id);
        pthread_mutex_unlock(&gates[gate_id].lock);
        return gate_id;
    }
    pthread_mutex_unlock(&gates[gate_id].lock);

    sem_post(&free_gates);
    return -1;
}

/* Déplace atomiquement le vol de target_gate vers fallback_gate
   et attribue target_gate à urgent_flight. Retourne 0 si OK, -1 sinon. */
int displace_gate(int target_gate, int fallback_gate, const char *urgent_flight)
{
    if (urgent_flight == NULL ||
        target_gate < 0 || target_gate >= NB_GATES ||
        fallback_gate < 0 || fallback_gate >= NB_GATES ||
        target_gate == fallback_gate)
    {
        return -1;
    }

    /* Consomme le jeton correspondant à fallback_gate (non bloquant) */
    while (sem_trywait(&free_gates) == -1)
    {
        if (errno != EINTR)
        {
            return -1;
        }
    }

    /* Ordre croissant des indices : casse l'attente circulaire (Coffman) */
    int first = (target_gate < fallback_gate) ? target_gate : fallback_gate;
    int second = (target_gate < fallback_gate) ? fallback_gate : target_gate;

    pthread_mutex_lock(&gates[first].lock);
    pthread_mutex_lock(&gates[second].lock);

    int ok = 0;
    if (gates[target_gate].state == GATE_RESERVED &&
        gates[fallback_gate].state == GATE_FREE)
    {
        gates[fallback_gate].state = GATE_RESERVED;
        memmove(gates[fallback_gate].flight, gates[target_gate].flight, FLIGHT_ID_LEN);
        snprintf(gates[target_gate].flight, FLIGHT_ID_LEN, "%s", urgent_flight);
        ok = 1;
    }

    pthread_mutex_unlock(&gates[second].lock);
    pthread_mutex_unlock(&gates[first].lock);

    if (!ok)
    {
        sem_post(&free_gates);
        return -1;
    }
    return 0;
}

void release_gate(int gate_id)
{
    if (gate_id < 0 || gate_id >= NB_GATES)
    {
        return;
    }

    pthread_mutex_lock(&gates[gate_id].lock);
    int was_reserved = (gates[gate_id].state == GATE_RESERVED);
    if (was_reserved)
    {
        gates[gate_id].state = GATE_FREE;
        gates[gate_id].flight[0] = '\0';
    }
    pthread_mutex_unlock(&gates[gate_id].lock);

    /* On incrémente le sémaphore après avoir libéré le mutex */
    if (was_reserved)
    {
        sem_post(&free_gates);
    }
}

void gate_set_unavailable(int gate_id)
{
    if (gate_id < 0 || gate_id >= NB_GATES)
    {
        return;
    }

    for (;;)
    {
        pthread_mutex_lock(&gates[gate_id].lock);
        if (gates[gate_id].state == GATE_UNAVAILABLE)
        {
            pthread_mutex_unlock(&gates[gate_id].lock);
            return;
        }
        if (gates[gate_id].state == GATE_RESERVED)
        {
            /* Le jeton a déjà été consommé lors de la réservation */
            gates[gate_id].state = GATE_UNAVAILABLE;
            gates[gate_id].flight[0] = '\0';
            pthread_mutex_unlock(&gates[gate_id].lock);
            return;
        }
        /* Cas GATE_FREE : on consomme le jeton de façon atomique sous mutex */
        if (sem_trywait(&free_gates) == 0)
        {
            gates[gate_id].state = GATE_UNAVAILABLE;
            gates[gate_id].flight[0] = '\0';
            pthread_mutex_unlock(&gates[gate_id].lock);
            return;
        }
        /* Un autre thread vient de prendre un jeton et va réclamer une porte */
        pthread_mutex_unlock(&gates[gate_id].lock);
        sched_yield();
    }
}

const char *gate_owner(int gate_id, char *buf, size_t buf_len)
{
    if (buf == NULL || buf_len == 0)
    {
        return "NONE";
    }
    if (gate_id < 0 || gate_id >= NB_GATES)
    {
        snprintf(buf, buf_len, "NONE");
        return buf;
    }

    pthread_mutex_lock(&gates[gate_id].lock);
    if (gates[gate_id].state == GATE_RESERVED && gates[gate_id].flight[0] != '\0')
    {
        snprintf(buf, buf_len, "%s", gates[gate_id].flight);
    }
    else
    {
        snprintf(buf, buf_len, "NONE");
    }
    pthread_mutex_unlock(&gates[gate_id].lock);
    return buf;
}

gate_state_t gate_get_state(int gate_id)
{
    if (gate_id < 0 || gate_id >= NB_GATES)
    {
        return GATE_UNAVAILABLE;
    }

    pthread_mutex_lock(&gates[gate_id].lock);
    gate_state_t state = gates[gate_id].state;
    pthread_mutex_unlock(&gates[gate_id].lock);

    return state;
}

int gates_check_invariant(void)
{
    int free_count = 0, sv = 0;
    for (int i = 0; i < NB_GATES; i++)
    {
        pthread_mutex_lock(&gates[i].lock);
        if (gates[i].state == GATE_FREE)
        {
            free_count++;
        }
        pthread_mutex_unlock(&gates[i].lock);
    }
    sem_getvalue(&free_gates, &sv);
    return sv == free_count;
}