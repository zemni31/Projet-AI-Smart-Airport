/* Noeud P - Passagers : recoit DECISION de NODE_C. */
#include "net.h"
#include <stdio.h>
#include <string.h>

static int handler_p(const message_t *m, void *ctx)
{
    (void)ctx;
    if (strcmp(m->type, "DECISION") != 0) return 0;

    char flight[16] = "?", gate[8] = "?", action[32] = "?", prio[16] = "?";
    long long t0 = m->timestamp;

    json_get_str(m->payload, "flight", flight, sizeof flight);
    json_get_str(m->payload, "gate", gate, sizeof gate);
    json_get_str(m->payload, "action", action, sizeof action);
    json_get_str(m->payload, "priority", prio, sizeof prio);
    json_get_int(m->payload, "t0", &t0);

    log_msg("NODE_P",
            "%s pour %s -> porte %s (priorite %s) | evenement->passagers = %lld ms | latence C->P = %lld ms",
            action, flight, gate, prio, now_ms() - t0, now_ms() - m->timestamp);
    return 0;
}

int main(void)
{
    log_msg("NODE_P", "pret sur le port %d", PORT_P);
    return serve(PORT_P, handler_p, NULL);
}