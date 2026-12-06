/* Noeud C - Decision / Ordonnancement (conforme au rapport Projet_STR.pdf) :
 *   - Matrice des distances entre G12, G15, G18 et G20 (Table 1)
 *   - Planning initial : G12->TU701, G15->libre, G18->TU702, G20->TU703 (Table 2)
 *   - Regles de decision a profondeur 1 (Section 2.3) :
 *       * Vol sans correspondance : garde sa porte ou porte libre la plus proche (sans IA)
 *       * Vol normal avec correspondance : garde sa porte si disponible, sinon porte libre
 *         minimisant dist(prevue, cand) + dist(cand, depart)
 *       * Vol urgent (retard > 0 et risque >= 0.80) : evalue portes libres + portes de vols
 *         normaux sans correspondance (exclut vols avec correspondance et vols urgents),
 *         choisit le risque minimal et deplace eventuellement le vol sans correspondance
 *         vers la porte libre la plus proche (profondeur max 1).
 */
#include "net.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#define URGENT_THRESHOLD 0.80
#define NB_GATES         4
#define MAX_FLIGHTS      16

/* Table 1 : distances de marche entre portes (en metres) */
static const double DIST[NB_GATES][NB_GATES] = {
    /*        G12    G15    G18    G20 */
    /* G12 */ {   0,   300,   500,   750 },
    /* G15 */ { 300,     0,   200,   450 },
    /* G18 */ { 500,   200,     0,   250 },
    /* G20 */ { 750,   450,   250,     0 },
};

typedef enum {
    GATE_FREE = 0,
    GATE_RESERVED,
    GATE_UNAVAILABLE
} gate_status_t;

typedef struct {
    char          id[8];
    gate_status_t status;
    char          flight[16];    /* vol actuellement affecte, ou "" */
} gate_t;

typedef struct {
    char   id[16];
    char   planned_gate[8];
    char   gate[8];
    char   dep_gate[8];          /* porte du vol suivant en correspondance, ou "" */
    int    nb_connections;
    int    urgent;               /* 1 = urgent, 0 = normal */
    int    displaced;            /* 1 = deja deplace (profondeur 1 max) */
    double risk;
    int    decided;              /* 1 = decision deja prise pour ce retard */
    double decided_delay;        /* retard pour lequel elle a ete prise    */
} flight_state_t;

/* Planning initial (Table 2) : seule G15 est libre au demarrage */
static gate_t gates[NB_GATES] = {
    { "G12", GATE_RESERVED, "TU701" },
    { "G15", GATE_FREE,     ""      },
    { "G18", GATE_RESERVED, "TU702" },
    { "G20", GATE_RESERVED, "TU703" },
};

static flight_state_t flights[MAX_FLIGHTS] = {
    { "TU701", "G12", "G12", "G20", 35, 0, 0, -1.0, 0, 0.0 },
    { "TU702", "G18", "G18", "",     0, 0, 0,  0.0, 0, 0.0 },
    { "TU703", "G20", "G20", "G15", 30, 0, 0, -1.0, 0, 0.0 },
};
static int nb_flights = 3;

static double          g_security_wait = 12.0;
static pthread_mutex_t state_lock      = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t decision_lock   = PTHREAD_MUTEX_INITIALIZER;  /* un seul evenement decide a la fois */

static node_t to_a, to_b, to_p;

/* ---------- Helpers (appeler avec state_lock pris) ---------- */

static int gate_index(const char *id)
{
    if (!id || !*id) return -1;
    for (int i = 0; i < NB_GATES; i++)
        if (strcmp(gates[i].id, id) == 0) return i;
    return -1;
}

static flight_state_t *find_flight(const char *id)
{
    for (int i = 0; i < nb_flights; i++)
        if (strcmp(flights[i].id, id) == 0) return &flights[i];
    return NULL;
}

static flight_state_t *get_or_add_flight(const char *id)
{
    flight_state_t *f = find_flight(id);
    if (f) return f;
    if (nb_flights >= MAX_FLIGHTS) return NULL;
    f = &flights[nb_flights++];
    memset(f, 0, sizeof *f);
    snprintf(f->id, sizeof f->id, "%s", id);
    f->risk = -1.0;
    return f;
}

static int is_gate_usable_for(int g_idx, const char *flight_id)
{
    if (g_idx < 0 || g_idx >= NB_GATES) return 0;
    if (gates[g_idx].status == GATE_FREE) return 1;
    if (gates[g_idx].status == GATE_RESERVED &&
        strcmp(gates[g_idx].flight, flight_id) == 0)
        return 1;
    return 0;
}

static int is_displaceable_gate(int g_idx)
{
    if (g_idx < 0 || g_idx >= NB_GATES) return 0;
    if (gates[g_idx].status != GATE_RESERVED || !gates[g_idx].flight[0]) return 0;
    flight_state_t *other = find_flight(gates[g_idx].flight);
    if (!other) return 0;
    /* Profondeur 1 : seul un vol normal, sans correspondance et non deja deplace peut etre deplace */
    return (other->nb_connections == 0 && !other->urgent && !other->displaced);
}

static int find_closest_free_gate(int ref_idx, int exclude_idx)
{
    int best = -1;
    double best_d = 1e9;
    for (int i = 0; i < NB_GATES; i++) {
        if (i == exclude_idx || gates[i].status != GATE_FREE) continue;
        double d = (ref_idx >= 0) ? DIST[ref_idx][i] : 0.0;
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

static void assign_gate_locked(flight_state_t *f, int new_idx)
{
    int old_idx = gate_index(f->gate);
    if (old_idx >= 0 && old_idx != new_idx &&
        gates[old_idx].status == GATE_RESERVED &&
        strcmp(gates[old_idx].flight, f->id) == 0) {
        gates[old_idx].status = GATE_FREE;
        gates[old_idx].flight[0] = '\0';
    }
    gates[new_idx].status = GATE_RESERVED;
    snprintf(gates[new_idx].flight, sizeof gates[new_idx].flight, "%s", f->id);
    snprintf(f->gate, sizeof f->gate, "%s", gates[new_idx].id);
}

/* ---------- Envoi reseau (appeler hors state_lock) ---------- */

static int query_risk(const char *flight, const char *gate_id,
                      double delay, int nb_conn, double time_left,
                      double gate_dist, double sec_wait, double *out_risk)
{
    char req_pl[384];
    snprintf(req_pl, sizeof req_pl,
             "{\"flight\":\"%s\",\"gate\":\"%s\",\"delay\":%.1f,"
             "\"nb_connections\":%d,\"time_left\":%.1f,"
             "\"gate_distance\":%.1f,\"security_wait\":%.1f}",
             flight, gate_id, delay, nb_conn, time_left, gate_dist, sec_wait);

    message_t req, resp;
    msg_init(&req, "RISK_REQUEST", "NODE_C", req_pl);

    if (request_msg(&to_b, &req, &resp) < 0)
        return -1;   /* NODE_B injoignable */

    if (strcmp(resp.type, "RISK_RESULT") != 0 ||
        json_get_double(resp.payload, "risk", out_risk) < 0)
        return -2;   /* reponse invalide */

    return 0;
}

static void broadcast_decision(const char *flight, const char *gate_id,
                               double risk, const char *prio,
                               const char *action, long long t0, int notify_p)
{
    char pl[384];
    snprintf(pl, sizeof pl,
             "{\"flight\":\"%s\",\"gate\":\"%s\",\"risk\":%.3f,"
             "\"priority\":\"%s\",\"action\":\"%s\",\"t0\":%lld}",
             flight, gate_id, risk, prio, action, t0);

    message_t out_p, out_a;
    if (notify_p) {                       /* P ne traite que les groupes en correspondance */
        msg_init(&out_p, "DECISION", "NODE_C", pl);
        send_msg(&to_p, &out_p);
    }

    msg_init(&out_a, "DECISION", "NODE_C", pl);
    send_msg(&to_a, &out_a);
}

/* ---------- Gestion des evenements ---------- */

static void handle_gate_unavailable(const message_t *m)
{
    char gate_id[8] = "?";
    if (json_get_str(m->payload, "gate", gate_id, sizeof gate_id) < 0) return;

    pthread_mutex_lock(&state_lock);
    int idx = gate_index(gate_id);
    if (idx >= 0) {
        if (gates[idx].flight[0]) {
            flight_state_t *f = find_flight(gates[idx].flight);
            if (f && strcmp(f->gate, gate_id) == 0)
                f->gate[0] = '\0';
        }
        gates[idx].status = GATE_UNAVAILABLE;
        gates[idx].flight[0] = '\0';
    }
    pthread_mutex_unlock(&state_lock);

    log_msg("NODE_C", "GATE_UNAVAILABLE : porte %s marquee indisponible", gate_id);
}

static void handle_queue_alert(const message_t *m)
{
    double wait_min = 0;
    if (json_get_double(m->payload, "security_wait", &wait_min) < 0) return;

    pthread_mutex_lock(&state_lock);
    g_security_wait = wait_min;
    pthread_mutex_unlock(&state_lock);

    log_msg("NODE_C", "QUEUE_ALERT : attente securite mise a jour -> %.0f min", wait_min);
}

static void handle_flight_delay(const message_t *m)
{
    char flight_id[16] = "?", dep_gate_in[8] = "";
    double delay = 0.0, time_left = 0.0, sec_wait = 0.0;
    long long nb_conn_ll = -1, t0 = m->timestamp;

    json_get_str(m->payload, "flight", flight_id, sizeof flight_id);
    json_get_double(m->payload, "delay", &delay);
    json_get_int(m->payload, "nb_connections", &nb_conn_ll);
    json_get_double(m->payload, "time_left", &time_left);
    json_get_str(m->payload, "dep_gate", dep_gate_in, sizeof dep_gate_in);
    json_get_int(m->payload, "t0", &t0);
    int has_sec = (json_get_double(m->payload, "security_wait", &sec_wait) == 0);

    /* 1. Lecture du contexte du vol sous verrou */
    int nb_conn = 0, planned_idx = -1, dep_idx = -1, planned_usable = 0;
    char planned_name[8] = "-", dep_name[8] = "-";

    pthread_mutex_lock(&state_lock);
    flight_state_t *f = get_or_add_flight(flight_id);
    if (!f) {
        pthread_mutex_unlock(&state_lock);
        return;
    }
    if (f->decided && f->decided_delay == delay) {      /* retransmission : deja traite */
        pthread_mutex_unlock(&state_lock);
        log_msg("NODE_C", "FLIGHT_DELAY %s retard=%.0f deja traite : doublon ignore", flight_id, delay);
        return;
    }
    if (nb_conn_ll >= 0) f->nb_connections = (int)nb_conn_ll;
    if (dep_gate_in[0])  snprintf(f->dep_gate, sizeof f->dep_gate, "%s", dep_gate_in);
    if (!has_sec)        sec_wait = g_security_wait;

    nb_conn        = f->nb_connections;
    planned_idx    = gate_index(f->planned_gate);
    dep_idx        = gate_index(f->dep_gate);
    planned_usable = is_gate_usable_for(planned_idx, flight_id);
    if (planned_idx >= 0) snprintf(planned_name, sizeof planned_name, "%s", gates[planned_idx].id);
    if (dep_idx >= 0)     snprintf(dep_name, sizeof dep_name, "%s", gates[dep_idx].id);

    /* Cas A : vol sans correspondance -> pas d'appel IA */
    if (nb_conn == 0) {
        int chosen = planned_usable ? planned_idx : find_closest_free_gate(planned_idx, -1);
        if (chosen < 0) {
            pthread_mutex_unlock(&state_lock);
            log_msg("NODE_C", "ERREUR : aucune porte libre pour %s", flight_id);
            return;
        }
        assign_gate_locked(f, chosen);
        f->decided = 1;  f->decided_delay = delay;
        char chosen_name[8];
        snprintf(chosen_name, sizeof chosen_name, "%s", gates[chosen].id);
        pthread_mutex_unlock(&state_lock);

        log_msg("NODE_C", "DECISION %s (sans correspondance) : porte=%s priorite=NORMAL (sans IA)",
                flight_id, chosen_name);
        broadcast_decision(flight_id, chosen_name, 0.0, "NORMAL", "GATE_ASSIGNED", t0, 0);
        return;
    }
    pthread_mutex_unlock(&state_lock);

    /* Cas B : vol avec correspondance */
    log_msg("NODE_C", "FLIGHT_DELAY %s (retard=%.0f min, corresp=%d vers %s, porte prevue=%s)",
            flight_id, delay, nb_conn, dep_name, planned_name);

    int    is_urgent     = 0;
    int    b_unreachable = 0;
    int    best_idx      = -1;
    double best_risk     = 2.0;
    double max_risk      = -1.0;

    /* B1 : si la porte prevue est encore utilisable, evaluer d'abord son risque */
    if (planned_usable) {
        double d = (dep_idx >= 0) ? DIST[planned_idx][dep_idx] : 0.0;
        double r = 0.0;
        int qr = query_risk(flight_id, planned_name, delay, nb_conn, time_left, d, sec_wait, &r);
        if (qr == 0) {
            log_msg("NODE_C", "  porte %s (prevue, %.0f m -> %s) -> risque=%.2f (RTT %.3f ms)",
                    planned_name, d, dep_name, r, to_b.last_rtt_ms);
            best_idx  = planned_idx;
            best_risk = r;
            max_risk  = r;

            /* Vol normal avec porte prevue libre : il la garde (Section 2.3) */
            if (delay <= 0.0 || r < URGENT_THRESHOLD) {
                pthread_mutex_lock(&state_lock);
                f = find_flight(flight_id);
                if (f) {
                    assign_gate_locked(f, planned_idx);
                    f->risk   = r;
                    f->urgent = 0;
                    f->decided = 1;  f->decided_delay = delay;
                }
                pthread_mutex_unlock(&state_lock);

                log_msg("NODE_C", "DECISION %s : porte=%s risque=%.2f priorite=NORMAL (garde porte prevue)",
                        flight_id, planned_name, r);
                broadcast_decision(flight_id, planned_name, r, "NORMAL", "KEEP_PLANNED_GATE", t0, 1);
                return;
            }
            is_urgent = 1;
        } else if (qr == -1) {
            b_unreachable = 1;
        }
    }

    /* B2 : porte prevue indisponible, ou vol devenu urgent -> collecte des candidats */
    int  free_idx[NB_GATES], nb_free = 0;
    int  disp_idx[NB_GATES], nb_disp = 0;
    char disp_owner[NB_GATES][16];

    pthread_mutex_lock(&state_lock);
    for (int i = 0; i < NB_GATES; i++) {
        if (i == planned_idx && planned_usable) continue;
        if (gates[i].status == GATE_FREE) {
            free_idx[nb_free++] = i;
        } else if (is_displaceable_gate(i)) {
            disp_idx[nb_disp] = i;
            snprintf(disp_owner[nb_disp], sizeof disp_owner[nb_disp], "%s", gates[i].flight);
            nb_disp++;
        } else if (gates[i].status == GATE_RESERVED && strcmp(gates[i].flight, flight_id) != 0) {
            log_msg("NODE_C", "  porte %s exclue (prevue pour %s, protegee)",
                    gates[i].id, gates[i].flight);
        }
    }
    pthread_mutex_unlock(&state_lock);

    /* Evaluation des portes libres via NODE_B */
    for (int i = 0; i < nb_free && !b_unreachable; i++) {
        int g = free_idx[i];
        double d = (dep_idx >= 0) ? DIST[g][dep_idx] : 0.0;
        double r = 0.0;
        int qr = query_risk(flight_id, gates[g].id, delay, nb_conn, time_left, d, sec_wait, &r);
        if (qr == 0) {
            log_msg("NODE_C", "  porte %s (libre, %.0f m -> %s) -> risque=%.2f (RTT %.3f ms)",
                    gates[g].id, d, dep_name, r, to_b.last_rtt_ms);
            if (r > max_risk) max_risk = r;
            if (delay > 0.0 && r >= URGENT_THRESHOLD) is_urgent = 1;
            if (r < best_risk) {
                best_risk = r;
                best_idx  = g;
            }
        } else if (qr == -1) {
            b_unreachable = 1;   /* circuit breaker : ne pas retenter 5x sur les autres portes */
        }
    }

    /* Si vol urgent et au moins une porte libre pour le deplacement : evaluer les portes deplacables */
    if (!b_unreachable && is_urgent && nb_free > 0) {
        for (int i = 0; i < nb_disp && !b_unreachable; i++) {
            int g = disp_idx[i];
            double d = (dep_idx >= 0) ? DIST[g][dep_idx] : 0.0;
            double r = 0.0;
            int qr = query_risk(flight_id, gates[g].id, delay, nb_conn, time_left, d, sec_wait, &r);
            if (qr == 0) {
                log_msg("NODE_C", "  porte %s (prevue pour %s, %.0f m -> %s) -> risque=%.2f (RTT %.3f ms)",
                        gates[g].id, disp_owner[i], d, dep_name, r, to_b.last_rtt_ms);
                if (r > max_risk) max_risk = r;
                if (r < best_risk) {
                    best_risk = r;
                    best_idx  = g;
                }
            } else if (qr == -1) {
                b_unreachable = 1;
            }
        }
    }

    /* Selection finale selon les regles (Section 2.3) + mode degrade si NODE_B injoignable */
    int    chosen_idx = best_idx;
    double final_risk = best_risk;
    const char *prio  = is_urgent ? "URGENT" : "NORMAL";

    if (b_unreachable && chosen_idx < 0) {
        chosen_idx = planned_usable ? planned_idx : (nb_free > 0 ? free_idx[0] : -1);
        final_risk = -1.0;
        is_urgent  = 1;
        prio       = "URGENT";
        if (chosen_idx >= 0)
            log_msg("NODE_C", "MODE DEGRADE %s : NODE_B injoignable -> porte %s par defaut (URGENT)",
                    flight_id, gates[chosen_idx].id);
    } else if (!is_urgent && nb_free > 0) {
        /* Vol normal dont la porte prevue est indisponible :
         * porte libre minimisant dist(prevue, cand) + dist(cand, depart), tie-break sur dist(cand, depart) */
        int best_norm = free_idx[0];
        double best_sum = 1e9, best_dep = 1e9;
        for (int i = 0; i < nb_free; i++) {
            int g = free_idx[i];
            double d_arr = (planned_idx >= 0) ? DIST[planned_idx][g] : 0.0;
            double d_dep = (dep_idx >= 0)     ? DIST[g][dep_idx]     : 0.0;
            double total = d_arr + d_dep;
            if (total < best_sum || (total == best_sum && d_dep < best_dep)) {
                best_sum  = total;
                best_dep  = d_dep;
                best_norm = g;
            }
        }
        chosen_idx = best_norm;
    }

    if (chosen_idx < 0) {
        log_msg("NODE_C", "ERREUR : aucune porte disponible pour %s", flight_id);
        return;
    }

    /* Application de la decision (et deplacement eventuel a profondeur 1) sous verrou */
    int    moved = 0;
    char   chosen_name[8] = "?";
    char   moved_flight[16] = "", moved_from[8] = "", moved_to[8] = "";
    double moved_dist = 0.0;

    pthread_mutex_lock(&state_lock);
    if (gates[chosen_idx].status == GATE_RESERVED &&
        strcmp(gates[chosen_idx].flight, flight_id) != 0) {
        flight_state_t *other = find_flight(gates[chosen_idx].flight);
        if (other && is_displaceable_gate(chosen_idx)) {
            int other_plan = gate_index(other->planned_gate);
            int reloc = find_closest_free_gate(other_plan, chosen_idx);
            if (reloc >= 0) {
                snprintf(moved_flight, sizeof moved_flight, "%s", other->id);
                snprintf(moved_from, sizeof moved_from, "%s", gates[chosen_idx].id);
                snprintf(moved_to, sizeof moved_to, "%s", gates[reloc].id);
                moved_dist = (other_plan >= 0) ? DIST[other_plan][reloc] : 0.0;

                assign_gate_locked(other, reloc);
                other->displaced = 1;
                moved = 1;
            }
        }
    }

    f = find_flight(flight_id);
    if (f) {
        assign_gate_locked(f, chosen_idx);
        f->risk   = final_risk;
        f->urgent = is_urgent;
        f->decided = 1;  f->decided_delay = delay;
    }
    snprintf(chosen_name, sizeof chosen_name, "%s", gates[chosen_idx].id);
    pthread_mutex_unlock(&state_lock);

    log_msg("NODE_C", "DECISION %s : porte=%s risque=%.2f priorite=%s (max=%.2f)",
            flight_id, chosen_name, final_risk, prio, max_risk);
    if (moved)
        log_msg("NODE_C", "DEPLACEMENT %s : %s -> %s (%.0f m, profondeur 1, sans appel IA)",
                moved_flight, moved_from, moved_to, moved_dist);

    /* Diffusion des decisions vers P et A */
    broadcast_decision(flight_id, chosen_name, final_risk, prio, "HANDLE_CONNECTION_GROUP", t0, 1);
    if (moved)
        broadcast_decision(moved_flight, moved_to, 0.0, "NORMAL", "GATE_REASSIGNED", t0, 0);
}

static int handler_c(const message_t *m, void *ctx)
{
    (void)ctx;
    /* Les decisions sont serialisees : state_lock est relache pendant les appels
     * reseau a NODE_B, donc sans ce verrou deux vols pourraient viser la meme porte. */
    pthread_mutex_lock(&decision_lock);
    if (strcmp(m->type, "GATE_UNAVAILABLE") == 0) {
        handle_gate_unavailable(m);
    } else if (strcmp(m->type, "QUEUE_ALERT") == 0) {
        handle_queue_alert(m);
    } else if (strcmp(m->type, "FLIGHT_DELAY") == 0) {
        handle_flight_delay(m);
    }
    pthread_mutex_unlock(&decision_lock);
    return 0;
}

int main(void)
{
    node_init(&to_a, "NODE_A", "NODE_C", env_or("HOST_A", "127.0.0.1"), PORT_A);
    node_init(&to_b, "NODE_B", "NODE_C", env_or("HOST_B", "127.0.0.1"), PORT_B);
    node_init(&to_p, "NODE_P", "NODE_C", env_or("HOST_P", "127.0.0.1"), PORT_P);

    log_msg("NODE_C", "pret sur le port %d (seuil URGENT = %.2f)", PORT_C, URGENT_THRESHOLD);
    return serve(PORT_C, handler_c, NULL);
}