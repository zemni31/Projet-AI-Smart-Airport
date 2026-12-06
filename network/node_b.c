/* Noeud B - AI Predictor : serveur requete/reponse en C.
 * Recoit RISK_REQUEST, calcule le risque via ia_mock, repond RISK_RESULT. */
#include "net.h"
#include "ia_mock.h"

#include <stdio.h>
#include <string.h>

/* Construit une reponse d'erreur au lieu de planter si le message est incomplet */
static int reply_error(const message_t *req, message_t *resp, const char *why)
{
    char pl[160];
    snprintf(pl, sizeof pl, "{\"error\":\"%s\"}", why);
    msg_init(resp, "ERROR", "NODE_B", pl);
    resp->id = req->id;
    return 0;
}

static int on_request(const message_t *req, message_t *resp, void *ctx)
{
    (void)ctx;
    if (strcmp(req->type, "RISK_REQUEST") != 0)
        return reply_error(req, resp, "type attendu RISK_REQUEST");

    char flight[16], gate[8];
    double delay, conn, left, dist, sec;
    if (json_get_str(req->payload, "flight", flight, sizeof flight) < 0 ||
        json_get_str(req->payload, "gate", gate, sizeof gate) < 0 ||
        json_get_double(req->payload, "delay", &delay) < 0 ||
        json_get_double(req->payload, "nb_connections", &conn) < 0 ||
        json_get_double(req->payload, "time_left", &left) < 0 ||
        json_get_double(req->payload, "gate_distance", &dist) < 0 ||
        json_get_double(req->payload, "security_wait", &sec) < 0)
        return reply_error(req, resp, "champ manquant dans le payload");

    /* Temps d'inference mesure a part du temps reseau */
    double a = now_us_mono();
    double risk = predict_risk(delay, conn, left, dist, sec);
    double inf_ms = (now_us_mono() - a) / 1000.0;

    log_msg("NODE_B", "RISK_REQUEST %s porte %s -> risque=%.2f (inference %.3f ms)",
            flight, gate, risk, inf_ms);

    char pl[250];
    snprintf(pl, sizeof pl,
             "{\"flight\":\"%s\",\"gate\":\"%s\",\"risk\":%.4f,\"inference_ms\":%.3f}",
             flight, gate, risk, inf_ms);
    msg_init(resp, "RISK_RESULT", "NODE_B", pl);
    resp->id = req->id;
    return 0;
}

int main(void)
{
    log_msg("NODE_B", "pret sur le port %d", PORT_B);
    return serve_rpc(PORT_B, on_request, NULL);
}