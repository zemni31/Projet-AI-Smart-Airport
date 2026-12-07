#ifndef NET_H
#define NET_H
#include <stddef.h>
#include <pthread.h>
#define MSG_TYPE_LEN     32
#define MSG_ORIGIN_LEN   16
#define MSG_PAYLOAD_LEN  512

typedef struct {
    long      id;                        
    char      type[MSG_TYPE_LEN];        /* FLIGHT_DELAY, RISK_RESULT, ...       */
    char      origin[MSG_ORIGIN_LEN];    /* NODE_A, NODE_B, ...                  */
    long long timestamp;                 /* horodatage en millisecondes          */
    char      payload[MSG_PAYLOAD_LEN];  /* données utiles, en JSON (texte)      */
} message_t;

long long now_ms(void);                        /* heure actuelle en ms        */
long next_msg_id(void);
void log_msg(const char *who, const char *fmt, ...);  /* log horodaté   */

void msg_init(message_t *m, const char *type, const char *origin,
              const char *payload_json);
int  msg_to_json(const message_t *m, char *buf, size_t n);
int  msg_from_json(const char *line, message_t *m);

int  json_get_int(const char *json, const char *key, long long *out);
int  json_get_double(const char *json, const char *key, double *out);
int  json_get_str(const char *json, const char *key, char *out, size_t n);

/* Ports des noeuds */
#define PORT_A     5001   /* Noeud A : vols          */
#define PORT_B     5002   /* Noeud B : IA            */
#define PORT_C     5003   /* Noeud C : decision      */
#define PORT_P     5004   /* Noeud P : passagers     */
#define PORT_BENCH 5100   /* Serveur de mesure de latence */
#define LINE_MAX_LEN 1024

/* Connexion avec un tampon de lecture */
typedef struct {
    int    fd;
    char   buf[4096];
    size_t len;
} conn_t;

/* Fonction appelée pour chaque message reçu */
typedef int (*handler_t)(const message_t *m, void *ctx);

int serve(int port, handler_t h, void *ctx);

/* Un noeud distant, vu depuis l'emetteur */
typedef struct {
    char name[16];     /* destinataire,            */
    char self[16];     /* emetteur         */
    char host[64];
    int  port;
    conn_t conn;         /* connexion TCP, gardee ouverte        */
    pthread_mutex_t lock;         /* plusieurs threads peuvent emettre    */
    double last_rtt_ms;
    int last_retries;
} node_t;

const char *env_or(const char *name, const char *def);  /* variable d'env. */
void node_init(node_t *n, const char *name, const char *self,
               const char *host, int port);
int  send_msg(node_t *n, const message_t *m);   /* 0 = envoye, -1 = echec */

#define ACK_TIMEOUT_MS   500   /* attente max d'un ACK                 */
#define MAX_RETRIES      5     /* tentatives avant d'abandonner        */
#define RETRY_DELAY_MS   300   /* pause entre deux tentatives          */

int recv_msg(node_t *n, message_t *out);   /* lecture d'un message (0 / -1) */
double now_us_mono(void);

/* Mode requete/reponse : la reponse remplace l'ACK */
typedef int (*rpc_handler_t)(const message_t *req, message_t *resp, void *ctx);

int serve_rpc(int port, rpc_handler_t h, void *ctx);
int request_msg(node_t *n, const message_t *req, message_t *resp);
int serve_async(int port, handler_t h, void *ctx);

#endif
