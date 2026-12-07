/* Noeud A - Vols (Flight Monitor) :
 *   - ecoute sur PORT_A (via serve_async) pour recevoir DECISION de NODE_C
 *   - envoie les evenements du scenario (GATE_UNAVAILABLE, QUEUE_ALERT, FLIGHT_DELAY) a NODE_C
 *
 * Usage : ./node_a          (scenario TU701 seul + deplacement TU702)
 *         ./node_a multi    (TU701 + deplacement TU702 + TU703)
 */
#define _GNU_SOURCE
#include "net.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int handler_a(const message_t *m, void *ctx)
{
    (void)ctx;
    if (strcmp(m->type, "DECISION") != 0) return 0;

    char flight[16] = "?", gate[8] = "?", prio[16] = "?", action[32] = "?";
    double risk = -1.0;
    long long t0 = m->timestamp;

    json_get_str(m->payload, "flight", flight, sizeof flight);
    json_get_str(m->payload, "gate", gate, sizeof gate);
    json_get_str(m->payload, "priority", prio, sizeof prio);
    json_get_str(m->payload, "action", action, sizeof action);
    json_get_double(m->payload, "risk", &risk);
    json_get_int(m->payload, "t0", &t0);

    log_msg("NODE_A",
            "DECISION %s (%s) -> porte %s (risque=%.2f, priorite=%s) | evenement->decision = %lld ms",
            flight, action, gate, risk, prio, now_ms() - t0);
    return 0;
}

static void send_event(node_t *c, const char *type, const char *payload)
{
    message_t m;
    msg_init(&m, type, "NODE_A", payload);
    log_msg("NODE_A", "envoi %s -> NODE_C", type);
    if (send_msg(c, &m) == 0)
        log_msg("NODE_A", "ACK de NODE_C pour %s (RTT %.3f ms)", type, c->last_rtt_ms);
}

typedef struct {
    const char *id;
    const char *dep_gate;   /* porte du vol en correspondance (Table 2) */
    int delay;              /* retard annonce (min)                     */
    int conn;               /* passagers en correspondance              */
    int left;               /* marge time_left (min)                    */
    int sec;                /* attente securite (min)                   */
} flight_t;

int main(int argc, char **argv)
{
    node_t to_c;
    node_init(&to_c, "NODE_C", "NODE_A", env_or("HOST_C", "127.0.0.1"), PORT_C);

    if (serve_async(PORT_A, handler_a, NULL) < 0) return 1;
    log_msg("NODE_A", "pret sur le port %d", PORT_A);
    usleep(200 * 1000);   /* laisse le thread serveur ouvrir PORT_A */

    /* Contexte du scenario de reference (Section 2) : G12 HS, file securite = 12 min */
    send_event(&to_c, "GATE_UNAVAILABLE", "{\"gate\":\"G12\"}");
    send_event(&to_c, "QUEUE_ALERT",      "{\"security_wait\":12}");

    flight_t flights[] = {
        { "TU701", "G20", 20, 35, 10, 12 },   /* 35 corresp. vers TU810 (G20), marge 10 min */
        { "TU703", "G15",  5, 30, 25, 12 },   /* 30 corresp. vers TU820 (G15), marge 25 min */
    };
    int nb = (argc > 1 && strcmp(argv[1], "multi") == 0) ? 2 : 1;

    for (int i = 0; i < nb; i++) {
        flight_t *f = &flights[i];
        char pl[384];
        snprintf(pl, sizeof pl,
                 "{\"flight\":\"%s\",\"dep_gate\":\"%s\",\"delay\":%d,"
                 "\"nb_connections\":%d,\"time_left\":%d,\"security_wait\":%d,\"t0\":%lld}",
                 f->id, f->dep_gate, f->delay, f->conn, f->left, f->sec, now_ms());
        send_event(&to_c, "FLIGHT_DELAY", pl);
    }

    sleep(2);   /* laisse le temps aux DECISION de revenir avant de quitter */
    return 0;
}