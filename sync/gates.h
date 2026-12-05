#ifndef GATES_H
#define GATES_H

#include <stddef.h>
#include <pthread.h>
#include <semaphore.h>

#define NB_GATES 4
#define FLIGHT_ID_LEN 16

typedef enum
{
    GATE_FREE = 0,
    GATE_RESERVED,
    GATE_UNAVAILABLE
} gate_state_t;

typedef struct
{
    const char *name; /* "G12", "G15", "G18", "G20" */
    gate_state_t state;
    char flight[FLIGHT_ID_LEN]; /* vol affecté, "" si aucun */
    pthread_mutex_t lock;       /* protège l'état de CETTE porte */
} gate_t;

/* Cycle de vie */
void gates_init(void);
void gates_destroy(void);

/* Contrat d'interface commun (Rihab / Mayssa) */
int reserve_gate(const char *flight_id); /* retourne gate_id (0..3) ou -1 */
void release_gate(int gate_id);

/* Extensions cohérentes avec le scénario (M4 étape 6 & M8) */
int reserve_gate_timed(const char *flight_id, int timeout_ms);
int reserve_specific_gate(int gate_id, const char *flight_id);
int displace_gate(int target_gate, int fallback_gate, const char *urgent_flight);
void gate_set_unavailable(int gate_id);

/* Utilitaires (conversion index <-> nom pour les messages JSON) */
/* Utilitaires (conversion index <-> nom pour les messages JSON) */
const char *gate_name(int gate_id);
int gate_id_from_name(const char *name);
int gates_check_invariant(void);
const char *gate_owner(int gate_id, char *buf, size_t buf_len);

#endif /* GATES_H */