#define _GNU_SOURCE
#include "net.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* ====================== Utilitaires (etape 3) ====================== */

/* Heure murale en millisecondes (sert a l'horodatage des messages) */
long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* Horloge monotone en microsecondes : sert a mesurer des durees sans etre
 * perturbe par un changement d'heure du systeme. */
double now_us_mono(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
}

/* Identifiant unique : plusieurs threads peuvent en demander en meme temps,
 * donc on protege le compteur avec un mutex. */
static long g_next_id = 1000;
static pthread_mutex_t g_id_lock = PTHREAD_MUTEX_INITIALIZER;

long next_msg_id(void)
{
    pthread_mutex_lock(&g_id_lock);
    long v = ++g_next_id;
    pthread_mutex_unlock(&g_id_lock);
    return v;
}

/* Log : [HH:MM:SS.mmm] NOEUD   message */
void log_msg(const char *who, const char *fmt, ...)
{
    struct timespec ts;
    struct tm tm;
    char hms[16];
    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    strftime(hms, sizeof hms, "%H:%M:%S", &tm);

    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);

    /* un seul printf : les lignes de plusieurs threads ne se melangent pas */
    printf("[%s.%03ld] %-7s %s\n", hms, ts.tv_nsec / 1000000L, who, line);
    fflush(stdout);
}

/* Variable d'environnement avec valeur par defaut.
 * Ex. : HOST_B=192.168.1.20 ./node_c */
const char *env_or(const char *name, const char *def)
{
    const char *v = getenv(name);
    return (v && *v) ? v : def;
}

/* ====================== JSON minimal (etape 4) ====================== */
/* Suffisant pour notre format plat. Limites (a citer dans le rapport) :
 * pas de caractere d'echappement dans les chaines, pas d'objets imbriques. */

/* Retourne un pointeur juste apres  "key":  ou NULL si la cle est absente. */
static const char *find_key(const char *json, const char *key)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return NULL;
    p += strlen(pat);
    while (*p == ' ') p++;
    if (*p != ':') return NULL;
    p++;
    while (*p == ' ') p++;
    return p;
}

int json_get_int(const char *json, const char *key, long long *out)
{
    const char *p = find_key(json, key);
    if (!p) return -1;
    char *end;
    long long v = strtoll(p, &end, 10);
    if (end == p) return -1;
    *out = v;
    return 0;
}

int json_get_double(const char *json, const char *key, double *out)
{
    const char *p = find_key(json, key);
    if (!p) return -1;
    char *end;
    double v = strtod(p, &end);
    if (end == p) return -1;
    *out = v;
    return 0;
}

int json_get_str(const char *json, const char *key, char *out, size_t n)
{
    const char *p = find_key(json, key);
    if (!p || *p != '"') return -1;
    p++;
    const char *e = strchr(p, '"');
    if (!e || (size_t)(e - p) >= n) return -1;
    memcpy(out, p, e - p);
    out[e - p] = '\0';
    return 0;
}

/* ====================== Messages (etape 4) ====================== */

/* Remplit un message : id unique et horodatage automatiques. */
void msg_init(message_t *m, const char *type, const char *origin,
              const char *payload_json)
{
    memset(m, 0, sizeof *m);
    m->id = next_msg_id();
    snprintf(m->type, sizeof m->type, "%s", type);
    snprintf(m->origin, sizeof m->origin, "%s", origin);
    m->timestamp = now_ms();
    snprintf(m->payload, sizeof m->payload, "%s", payload_json ? payload_json : "{}");
}

/* message -> texte JSON. Retourne la longueur, ou -1 si le buffer est trop petit. */
int msg_to_json(const message_t *m, char *buf, size_t n)
{
    int len = snprintf(buf, n,
        "{\"id\":%ld,\"type\":\"%s\",\"origin\":\"%s\",\"timestamp\":%lld,\"payload\":%s}",
        m->id, m->type, m->origin, m->timestamp, m->payload);
    return (len < 0 || (size_t)len >= n) ? -1 : len;
}

/* texte JSON -> message. Retourne 0 si OK, -1 si le format est invalide. */
int msg_from_json(const char *line, message_t *m)
{
    memset(m, 0, sizeof *m);
    long long id, ts;
    if (json_get_int(line, "id", &id) < 0) return -1;
    if (json_get_int(line, "timestamp", &ts) < 0) return -1;
    if (json_get_str(line, "type", m->type, sizeof m->type) < 0) return -1;
    if (json_get_str(line, "origin", m->origin, sizeof m->origin) < 0) return -1;
    m->id = (long)id;
    m->timestamp = ts;

    /* le payload va de son '{' jusqu'a l'accolade fermante du message */
    const char *p = find_key(line, "payload");
    const char *end = strrchr(line, '}');
    if (!p || !end || end <= p) return -1;
    size_t len = (size_t)(end - p);
    if (len >= sizeof m->payload) return -1;
    memcpy(m->payload, p, len);
    m->payload[len] = '\0';
    return 0;
}

/* ====================== Lecture par lignes (etape 5) ====================== */

/* TCP est un flux d'octets : un recv() peut rendre la moitie d'un message ou
 * deux messages colles. On accumule dans c->buf jusqu'a trouver un '\n'. */
static int read_line(conn_t *c, char *out, size_t n)
{
    for (;;) {
        char *nl = memchr(c->buf, '\n', c->len);
        if (nl) {                                       /* une ligne complete */
            size_t l = (size_t)(nl - c->buf);
            if (l >= n) return -1;
            memcpy(out, c->buf, l);
            out[l] = '\0';
            memmove(c->buf, nl + 1, c->len - l - 1);    /* on garde la suite */
            c->len -= l + 1;
            return 0;
        }
        if (c->len >= sizeof c->buf) return -1;         /* ligne trop longue */
        ssize_t r = recv(c->fd, c->buf + c->len, sizeof c->buf - c->len, 0);
        if (r <= 0) return -1;                          /* ferme, erreur ou timeout */
        c->len += (size_t)r;
    }
}

static int conn_recv_msg(conn_t *c, message_t *m)
{
    char line[LINE_MAX_LEN];
    if (read_line(c, line, sizeof line) < 0) return -1;
    return msg_from_json(line, m);
}

/* Envoie tous les octets (send() peut n'en envoyer qu'une partie). */
static int send_all(int fd, const char *buf, size_t len)
{
    while (len > 0) {
        ssize_t w = send(fd, buf, len, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        buf += w;
        len -= (size_t)w;
    }
    return 0;
}

/* ====================== Serveur (etapes 5, 7 et 9) ====================== */

typedef struct {
    int           fd;
    handler_t     h;      /* mode message + ACK                */
    rpc_handler_t r;      /* non NULL = mode requete/reponse   */
    void         *ctx;
} client_arg_t;

/* Un thread par client connecte */
static void *client_thread(void *a)
{
    client_arg_t arg = *(client_arg_t *)a;
    free(a);

    conn_t c;
    memset(&c, 0, sizeof c);
    c.fd = arg.fd;

    long last_id = -1;
    message_t m;
    while (conn_recv_msg(&c, &m) == 0) {

        /* ---- Mode requete/reponse : la reponse remplace l'ACK ---- */
        if (arg.r) {
            message_t resp;
            memset(&resp, 0, sizeof resp);
            if (arg.r(&m, &resp, arg.ctx) == 0) {
                char rl[LINE_MAX_LEN];
                int rn = msg_to_json(&resp, rl, sizeof rl - 1);
                if (rn > 0) {
                    rl[rn++] = '\n';
                    if (send_all(c.fd, rl, (size_t)rn) < 0) break;
                }
            }
            continue;
        }

        /* ---- Mode message + ACK ---- */
        if (strcmp(m.type, "ACK") == 0) continue;

        /* 1. ACK immediat (meme pour un doublon retransmis) */
        char pl[64], line[LINE_MAX_LEN];
        snprintf(pl, sizeof pl, "{\"ack\":%ld}", m.id);
        message_t ack;
        msg_init(&ack, "ACK", "NET", pl);
        int len = msg_to_json(&ack, line, sizeof line - 1);
        if (len > 0) {
            line[len++] = '\n';
            if (send_all(c.fd, line, (size_t)len) < 0) break;
        }

        /* 2. Doublon (retransmission apres un ACK perdu) -> on ignore */
        if (m.id == last_id) continue;
        last_id = m.id;

        /* 3. Traitement applicatif */
        arg.h(&m, arg.ctx);
    }
    close(arg.fd);
    return NULL;
}

static int serve_impl(int port, handler_t h, rpc_handler_t r, void *ctx)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return -1; }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(s, (struct sockaddr *)&addr, sizeof addr) < 0) {
        perror("bind");
        close(s);
        return -1;
    }
    listen(s, 16);

    for (;;) {
        int fd = accept(s, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);

        client_arg_t *a = malloc(sizeof *a);
        a->fd = fd; a->h = h; a->r = r; a->ctx = ctx;
        pthread_t t;
        pthread_create(&t, NULL, client_thread, a);
        pthread_detach(t);
    }
    close(s);
    return 0;
}

/* Serveur message + ACK (bloquant) */
int serve(int port, handler_t h, void *ctx)
{
    return serve_impl(port, h, NULL, ctx);
}

/* Serveur requete/reponse (bloquant) */
int serve_rpc(int port, rpc_handler_t r, void *ctx)
{
    return serve_impl(port, NULL, r, ctx);
}

/* Serveur message + ACK lance dans un thread : rend la main tout de suite. */
typedef struct { int port; handler_t h; void *ctx; } serve_arg_t;

static void *serve_thread(void *a)
{
    serve_arg_t arg = *(serve_arg_t *)a;
    free(a);
    serve(arg.port, arg.h, arg.ctx);
    return NULL;
}

int serve_async(int port, handler_t h, void *ctx)
{
    serve_arg_t *a = malloc(sizeof *a);
    a->port = port; a->h = h; a->ctx = ctx;
    pthread_t t;
    if (pthread_create(&t, NULL, serve_thread, a) != 0) return -1;
    pthread_detach(t);
    return 0;
}

/* ====================== Cote emetteur (etapes 6, 7 et 9) ====================== */

/* Ouvre une connexion TCP vers host:port. Retourne le descripteur ou -1. */
static int tcp_connect_once(const char *host, int port)
{
    struct addrinfo hints, *res;
    char ps[8];
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(ps, sizeof ps, "%d", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0) return -1;

    int fd = socket(res->ai_family, res->ai_socktype, 0);
    if (fd < 0) { freeaddrinfo(res); return -1; }
    if (connect(fd, res->ai_addr, res->ai_addrlen) < 0) {
        close(fd);
        freeaddrinfo(res);
        return -1;
    }
    freeaddrinfo(res);

    /* petits messages : on ne veut pas que TCP les retarde (algorithme de Nagle) */
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);

    /* delai d'attente en lecture : sert au timeout de l'ACK / de la reponse */
    struct timeval tv = { ACK_TIMEOUT_MS / 1000, (ACK_TIMEOUT_MS % 1000) * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    return fd;
}

void node_init(node_t *n, const char *name, const char *self,
               const char *host, int port)
{
    memset(n, 0, sizeof *n);
    snprintf(n->name, sizeof n->name, "%s", name);
    snprintf(n->self, sizeof n->self, "%s", self);
    snprintf(n->host, sizeof n->host, "%s", host);
    n->port = port;
    n->conn.fd = -1;                       /* pas encore connecte */
    pthread_mutex_init(&n->lock, NULL);
}

static void drop_connection(node_t *n)
{
    if (n->conn.fd >= 0) close(n->conn.fd);
    n->conn.fd = -1;
    n->conn.len = 0;
}

/* Envoie un message et attend l'ACK. Retransmet en cas d'echec.
 * Se connecte au premier appel puis reutilise la connexion. */
int send_msg(node_t *n, const message_t *m)
{
    char line[LINE_MAX_LEN];
    int len = msg_to_json(m, line, sizeof line - 1);
    if (len < 0) return -1;
    line[len++] = '\n';

    pthread_mutex_lock(&n->lock);
    int result = -1;
    n->last_retries = 0;

    for (int attempt = 1; attempt <= MAX_RETRIES; attempt++) {
        if (n->conn.fd < 0) {
            n->conn.fd = tcp_connect_once(n->host, n->port);
            n->conn.len = 0;
        }
        if (n->conn.fd >= 0) {
            double t0 = now_us_mono();
            if (send_all(n->conn.fd, line, (size_t)len) == 0) {
                /* on lit jusqu'a l'ACK portant notre id (on ignore les ACK en retard) */
                for (;;) {
                    message_t ack;
                    if (conn_recv_msg(&n->conn, &ack) < 0) break;    /* timeout */
                    long long acked;
                    if (strcmp(ack.type, "ACK") == 0 &&
                        json_get_int(ack.payload, "ack", &acked) == 0 &&
                        acked == m->id) {
                        n->last_rtt_ms = (now_us_mono() - t0) / 1000.0;
                        result = 0;
                        break;
                    }
                }
                if (result == 0) break;
            }
            drop_connection(n);            /* connexion morte ou ACK perdu */
        }
        n->last_retries = attempt;
        if (attempt < MAX_RETRIES) {
            log_msg(n->self, "ECHEC vers %s (%s:%d) - tentative %d/%d, nouvel essai dans %d ms",
                    n->name, n->host, n->port, attempt, MAX_RETRIES, RETRY_DELAY_MS);
            usleep(RETRY_DELAY_MS * 1000);
        }
    }
    if (result < 0)
        log_msg(n->self, "ABANDON : %s injoignable apres %d tentatives (msg id=%ld, type=%s)",
                n->name, MAX_RETRIES, m->id, m->type);
    pthread_mutex_unlock(&n->lock);
    return result;
}

/* Lit un message sur la connexion du noeud (0 = ok, -1 = erreur/timeout). */
int recv_msg(node_t *n, message_t *out)
{
    return conn_recv_msg(&n->conn, out);
}

/* Envoie une requete et attend la reponse portant le meme id.
 * Meme logique de retransmission que send_msg. Le type de la reponse
 * (RISK_RESULT, ERROR...) est verifie par l'appelant. */
int request_msg(node_t *n, const message_t *req, message_t *resp)
{
    char line[LINE_MAX_LEN];
    int len = msg_to_json(req, line, sizeof line - 1);
    if (len < 0) return -1;
    line[len++] = '\n';

    pthread_mutex_lock(&n->lock);
    int result = -1;
    n->last_retries = 0;

    for (int attempt = 1; attempt <= MAX_RETRIES; attempt++) {
        if (n->conn.fd < 0) {
            n->conn.fd = tcp_connect_once(n->host, n->port);
            n->conn.len = 0;
        }
        if (n->conn.fd >= 0) {
            double t0 = now_us_mono();
            if (send_all(n->conn.fd, line, (size_t)len) == 0) {
                for (;;) {
                    message_t r;
                    if (conn_recv_msg(&n->conn, &r) < 0) break;      /* timeout */
                    if (r.id == req->id && strcmp(r.type, "ACK") != 0) {
                        *resp = r;
                        n->last_rtt_ms = (now_us_mono() - t0) / 1000.0;
                        result = 0;
                        break;
                    }                  /* sinon : reponse en retard, on l'ignore */
                }
                if (result == 0) break;
            }
            drop_connection(n);
        }
        n->last_retries = attempt;
        if (attempt < MAX_RETRIES) {
            log_msg(n->self, "ECHEC requete vers %s (%s:%d) - tentative %d/%d",
                    n->name, n->host, n->port, attempt, MAX_RETRIES);
            usleep(RETRY_DELAY_MS * 1000);
        }
    }
    if (result < 0)
        log_msg(n->self, "ABANDON : %s ne repond pas (requete id=%ld, type=%s)",
                n->name, req->id, req->type);
    pthread_mutex_unlock(&n->lock);
    return result;
}