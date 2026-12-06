/*
 * ============================================================================
 *  AI SMART AIRPORT - Milestone 3 : Threads POSIX et modelisation temps reel
 *  Auteur : Mayssa
 *  Aligne sur : "AI Smart Airport : scenario de reference" et
 *               "Specification et architecture" (format de messages commun)
 * ============================================================================
 *
 *  Taches (parametres du scenario, section 6) :
 *    T1  Surveillance des vols    noeud A  periodique  P=100 ms D=100 ms C=5 ms   critique
 *    T2  Surveillance des files   noeud A  periodique  P=500 ms D=500 ms C=10 ms  non critique
 *    T3  Prediction IA            noeud B  sporadique  D=200 ms C=10..50 ms       critique
 *    T4  Decisions et ressources  noeud C  sporadique  D=100 ms C=20 ms           critique *
 *  Dans ce milestone, les trois noeuds sont des THREADS du meme processus
 *  (la distribution sur sockets est le milestone 7, par Mariem). Les threads
 *  s'echangent deja des messages du FORMAT COMMUN (id, type, origin,
 *  timestamp, payload) : il suffira de remplacer les files par des sockets.
 *
 *  Flux (chronologie du scenario, 1 minute simulee = 1000 ms reelles) :
 *    10h05  T1 recoit FLIGHT_DELAY TU701 (20 min)           -> T4
 *    10h06  T1 recoit GATE_UNAVAILABLE G12                  -> T4
 *    10h07  file securite = 120 : T2 detecte -> QUEUE_ALERT -> T4
 *    10h08  T1 recoit FLIGHT_DELAY TU703 (5 min)            -> T4 -> T3 (risque 0,41)
 *           T1 recoit GATE_REQUEST TU701                    -> T4
 *           T4 envoie RISK_REQUEST (G15, G18) -> T3 -> RISK_RESULT (0,87 ; 0,62)
 *           T4 : DECISION TU701 = G18, TU702 deplace vers G15
 *    10h09  T1 recoit GATE_REQUEST TU703 -> T4 : DECISION G20
 *
 *  Compilation : make   (compile avec ../sync/gates.c)
 *  Execution   : ./airport            scenario nominal, IA factice (30 ms)
 *                ./airport 10         + 10 demandes de risque simultanees (surcharge de T3)
 *                ./airport 10 multi   idem, sans fixer sur un seul CPU
 *                ./airport 0 ai       avec le modele de Malek (lancer avant ia/risk_server.py)
 *
 *  Par defaut tous les threads sont fixes sur UN coeur (processeur unique simule).
 *
 *  Integration :
 *    - portes   -> module d'synchronisation (sync/gates.c) : reserve_specific_gate, displace_gate,
 *                  gate_set_unavailable, gate_owner, gates_check_invariant
 *    - risque   -> modele IA via ia/risk_server.py (option "ai") ;
 *                  predict_risk() factice conserve pour les tests sans Python
 * ============================================================================
 */

#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "gates.h"        /* module de synchronisation d'Emna (sync/gates.c) */

/* ---------------------------------------------------------------------------
 *  Parametres
 * ------------------------------------------------------------------------- */
#define SIM_MIN_MS        1000     /* 1 minute simulee = 1000 ms reelles      */
#define T_1005            1000     /* 10h05 se produit a t = 1000 ms          */
#define SIM_END_MS        6500
#define QCAP              256

#define T1_EXEC_MS        5.0      /* C de T1 (scenario)                      */
#define T2_EXEC_MS        10.0     /* C de T2 (scenario)                      */
#define T3_EXEC_MS        30.0     /* C de T3 : milieu de 10..50 ms           */
#define T4_DECIDE_MS      20.0     /* C de T4 (scenario) : decision complete  */
#define T4_LIGHT_MS       3.0      /* mise a jour d'etat / reception simple   */
#define URGENT_THRESHOLD  0.80
#define QUEUE_THRESHOLD   100      /* seuil de QUEUE_ALERT (personnes)        */

/* ---------------------------------------------------------------------------
 *  1. Outils de temps
 * ------------------------------------------------------------------------- */
static struct timespec t_start;

static void ts_add_ms(struct timespec *t, long ms) {
    t->tv_nsec += ms * 1000000L;
    while (t->tv_nsec >= 1000000000L) { t->tv_nsec -= 1000000000L; t->tv_sec++; }
}
static double ts_diff_ms(const struct timespec *a, const struct timespec *b) {
    return (a->tv_sec - b->tv_sec) * 1000.0 + (a->tv_nsec - b->tv_nsec) / 1e6;
}
static struct timespec now_ts(void) {
    struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n); return n;
}
static double now_rel_ms(void) { struct timespec n = now_ts(); return ts_diff_ms(&n, &t_start); }
static long long wall_ms(void) {                 /* horodatage des messages */
    struct timespec t; clock_gettime(CLOCK_REALTIME, &t);
    return (long long)t.tv_sec * 1000LL + t.tv_nsec / 1000000L;
}
/* Charge CPU simulee (attente ACTIVE : une vraie tache consomme du CPU) */
static void busy_ms(double ms) {
    struct timespec s = now_ts(), n;
    do { n = now_ts(); } while (ts_diff_ms(&n, &s) < ms);
}

/* ---------------------------------------------------------------------------
 *  2. Donnees du scenario (vols, portes, distances)
 * ------------------------------------------------------------------------- */
enum { TU701, TU702, TU703, NF };
enum { G12, G15, G18, G20, NG };
static const char *FN[NF]  = {"TU701", "TU702", "TU703"};
static const char *GN[NG]  = {"G12", "G15", "G18", "G20"};
static const int DIST[NG][NG] = {       /* metres, portes alignees */
    {  0, 300, 500, 750},
    {300,   0, 200, 450},
    {500, 200,   0, 250},
    {750, 450, 250,   0}};

typedef enum { ST_NORMAL, ST_URGENT, ST_UNKNOWN } status_t;
typedef struct {
    int plan_arr;      /* arrivee prevue, en minutes depuis 0h00        */
    int planned_gate;  /* porte prevue                                  */
    int assigned;      /* porte attribuee                               */
    int has_conn, nb_conn, dep_gate, dep_min;   /* correspondance       */
    int delay;         /* retard annonce par le vol (min)               */
    status_t status;
} flight_t;

static flight_t F[NF] = {
  /* TU701 : 10h20 G12, 35 corresp. vers TU810 11h15 depuis G20.
   * Statut URGENT pose par le scenario (risque 0,87 >= 0,80).          */
  { 620, G12, G12, 1, 35, G20, 675, 0, ST_URGENT  },
  /* TU702 : 10h30 G18, aucune correspondance                           */
  { 630, G18, G18, 0,  0, -1,    0, 0, ST_NORMAL  },
  /* TU703 : 10h45 G20, 30 corresp. vers TU820 11h40 depuis G15.
   * Statut inconnu : il sera classe d'apres le risque calcule par T3.  */
  { 645, G20, G20, 1, 30, G15, 700, 0, ST_UNKNOWN },
};

/* ---------------------------------------------------------------------------
 *  Portes : gerees par le module d'synchronisation (sync/gates.[ch]) : semaphore compteur
 *  + un mutex par porte. Indices identiques : 0=G12 1=G15 2=G18 3=G20.
 * ------------------------------------------------------------------------- */
static int unavail[NG];

static int owner_of(int g) {                      /* vol qui detient la porte, -1 si aucun */
    char b[FLIGHT_ID_LEN];
    gate_owner(g, b, sizeof b);
    for (int f = 0; f < NF; f++) if (strcmp(b, FN[f]) == 0) return f;
    return -1;
}
static int gate_is_free(int g) { return !unavail[g] && owner_of(g) < 0; }

static int time_left(int f) {       /* marge = depart - arrivee estimee - 15 - 10 */
    return F[f].dep_min - (F[f].plan_arr + F[f].delay) - 15 - 10;
}

/* ---------------------------------------------------------------------------
 *  3. Messages au FORMAT COMMUN : id, type, origin, timestamp, payload
 * ------------------------------------------------------------------------- */
typedef enum { M_FLIGHT_DELAY, M_GATE_UNAVAILABLE, M_QUEUE_ALERT, M_GATE_REQUEST,
               M_RISK_REQUEST, M_RISK_RESULT, M_DECISION } mtype_t;
static const char *MT[] = {"FLIGHT_DELAY", "GATE_UNAVAILABLE", "QUEUE_ALERT",
    "GATE_REQUEST", "RISK_REQUEST", "RISK_RESULT", "DECISION"};

typedef struct {
    int id; mtype_t type; const char *origin; long long ts;   /* champs communs */
    /* contenu du payload (rendu en JSON par payload_json) */
    int flight, gate, delay, nb_conn, tleft, gate_dist, sec_wait, queue, wait;
    double risk;
    int disp_flight, disp_gate;                               /* DECISION       */
    /* metadonnees de mesure (ne font pas partie du message reseau) */
    struct timespec t_sched;    /* instant theorique d'arrivee (script)        */
    struct timespec t_origin;   /* instant de reception par T1                 */
    struct timespec t_enq;      /* entree dans la file du thread courant       */
} msg_t;

static int next_id = 1000;
static msg_t msg_new(mtype_t t, const char *origin) {
    msg_t m; memset(&m, 0, sizeof m);
    m.id = __sync_fetch_and_add(&next_id, 1);
    m.type = t; m.origin = origin; m.ts = wall_ms();
    m.flight = m.gate = m.disp_flight = m.disp_gate = -1;
    return m;
}

static void payload_json(const msg_t *m, char *o, size_t n) {
    int f = m->flight;
    switch (m->type) {
    case M_FLIGHT_DELAY: {
        int e = F[f].plan_arr + m->delay;
        snprintf(o, n, "{\"flight\":\"%s\",\"delay\":%d,\"eta\":\"%02d:%02d\"}",
                 FN[f], m->delay, e / 60, e % 60); break; }
    case M_GATE_UNAVAILABLE:
        snprintf(o, n, "{\"gate\":\"%s\"}", GN[m->gate]); break;
    case M_QUEUE_ALERT:
        snprintf(o, n, "{\"queue\":%d,\"wait\":%d}", m->queue, m->wait); break;
    case M_GATE_REQUEST:
        snprintf(o, n, "{\"flight\":\"%s\",\"planned_gate\":\"%s\",\"nb_connections\":%d}",
                 FN[f], GN[F[f].planned_gate], F[f].nb_conn); break;
    case M_RISK_REQUEST:
        snprintf(o, n, "{\"flight\":\"%s\",\"gate\":\"%s\",\"delay\":%d,\"nb_connections\":%d,"
                 "\"time_left\":%d,\"gate_distance\":%d,\"security_wait\":%d}",
                 FN[f], GN[m->gate], m->delay, m->nb_conn, m->tleft, m->gate_dist, m->sec_wait); break;
    case M_RISK_RESULT:
        snprintf(o, n, "{\"flight\":\"%s\",\"gate\":\"%s\",\"risk\":%.2f}",
                 FN[f], GN[m->gate], m->risk); break;
    case M_DECISION:
        if (m->gate < 0) snprintf(o, n, "{\"flight\":\"%s\",\"gate\":-1,\"displaced\":[]}", FN[f]);
        else if (m->disp_flight < 0)
            snprintf(o, n, "{\"flight\":\"%s\",\"gate\":\"%s\",\"displaced\":[]}", FN[f], GN[m->gate]);
        else
            snprintf(o, n, "{\"flight\":\"%s\",\"gate\":\"%s\",\"displaced\":[{\"flight\":\"%s\",\"gate\":\"%s\"}]}",
                     FN[f], GN[m->gate], FN[m->disp_flight], GN[m->disp_gate]);
        break;
    }
}

/* ---------------------------------------------------------------------------
 *  4. Journal (un mutex evite que les lignes se melangent)
 * ------------------------------------------------------------------------- */
static pthread_mutex_t log_mtx = PTHREAD_MUTEX_INITIALIZER;

static void log_msg(const char *task, const char *dir, const msg_t *m) {
    char p[320]; payload_json(m, p, sizeof p);
    pthread_mutex_lock(&log_mtx);
    printf("[%8.1f ms] %-2s %-6s %-16s #%d %s %s\n", now_rel_ms(), task, dir,
           MT[m->type], m->id, m->origin, p);
    pthread_mutex_unlock(&log_mtx);
}
static void log_info(const char *task, const char *fmt, ...) {
    char b[256]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    pthread_mutex_lock(&log_mtx);
    printf("[%8.1f ms] %-2s %s\n", now_rel_ms(), task, b);
    pthread_mutex_unlock(&log_mtx);
}

/* ---------------------------------------------------------------------------
 *  5. Statistiques par tache
 * ------------------------------------------------------------------------- */
typedef struct {
    const char *name, *node, *type;
    double period_ms, deadline_ms;
    long count, misses;
    double sum_exec, max_exec, max_resp, max_jitter;
} stats_t;

static stats_t S[4] = {
    {"T1", "A", "periodique", 100, 100, 0, 0, 0, 0, 0, 0},
    {"T2", "A", "periodique", 500, 500, 0, 0, 0, 0, 0, 0},
    {"T3", "B", "sporadique",   0, 200, 0, 0, 0, 0, 0, 0},
    {"T4", "C", "sporadique",   0, 100, 0, 0, 0, 0, 0, 0},
};
static pthread_mutex_t stats_mtx = PTHREAD_MUTEX_INITIALIZER;

static void record(stats_t *s, double exec, double resp, double jitter) {
    pthread_mutex_lock(&stats_mtx);
    s->count++;
    s->sum_exec += exec; if (exec > s->max_exec) s->max_exec = exec;
    if (resp > s->max_resp) s->max_resp = resp;
    if (jitter > s->max_jitter) s->max_jitter = jitter;
    if (resp > s->deadline_ms) s->misses++;
    pthread_mutex_unlock(&stats_mtx);
}

/* Latences de bout en bout : message recu par T1 -> DECISION emis par T4 */
typedef struct { int flight; double from_recv, from_sched; } lat_t;
static lat_t LAT[16]; static int nlat = 0;

/* ---------------------------------------------------------------------------
 *  6. File de messages bloquante (moniteur : mutex + variable de condition)
 * ------------------------------------------------------------------------- */
typedef struct {
    msg_t buf[QCAP]; int head, tail, count;
    pthread_mutex_t m; pthread_cond_t c;
} queue_t;
static queue_t q3 = { .m = PTHREAD_MUTEX_INITIALIZER, .c = PTHREAD_COND_INITIALIZER };
static queue_t q4 = { .m = PTHREAD_MUTEX_INITIALIZER, .c = PTHREAD_COND_INITIALIZER };
static volatile int running = 1;

static void q_push(queue_t *q, msg_t e) {
    e.t_enq = now_ts();
    pthread_mutex_lock(&q->m);
    if (q->count < QCAP) { q->buf[q->tail] = e; q->tail = (q->tail + 1) % QCAP; q->count++; }
    pthread_cond_signal(&q->c);
    pthread_mutex_unlock(&q->m);
}
static int q_pop(queue_t *q, msg_t *e) {
    pthread_mutex_lock(&q->m);
    while (q->count == 0 && running)            /* while : reveils intempestifs */
        pthread_cond_wait(&q->c, &q->m);        /* dort sans consommer de CPU   */
    if (q->count == 0) { pthread_mutex_unlock(&q->m); return 0; }
    *e = q->buf[q->head]; q->head = (q->head + 1) % QCAP; q->count--;
    pthread_mutex_unlock(&q->m);
    return 1;
}

/* ---------------------------------------------------------------------------
 *  7. predict_risk 
 * ------------------------------------------------------------------------- */
static double predict_risk(int delay, int nb_conn, int tleft, int gate_dist, int sec_wait) {
    (void)nb_conn; (void)tleft; (void)sec_wait;
    busy_ms(T3_EXEC_MS);                         /* temps d'inference simule */
    if (delay == 20 && gate_dist == 450) return 0.87;   /* TU701 via G15 */
    if (delay == 20 && gate_dist == 250) return 0.62;   /* TU701 via G18 */
    if (delay ==  5 && gate_dist == 450) return 0.41;   /* TU703 via G20 (G20 -> G15 = 450 m) */
    return 0.50;
}

/* ---------------------------------------------------------------------------
 *  8. Script d'evenements recus par T1 (heures du scenario)
 * ------------------------------------------------------------------------- */
typedef struct { long at_ms; mtype_t type; int flight, gate, delay; } script_t;
static const script_t SCRIPT[] = {
    { T_1005 + 0 * SIM_MIN_MS, M_FLIGHT_DELAY,     TU701, -1, 20 },  /* 10h05 */
    { T_1005 + 1 * SIM_MIN_MS, M_GATE_UNAVAILABLE,  -1, G12,  0 },  /* 10h06 */
    { T_1005 + 3 * SIM_MIN_MS, M_FLIGHT_DELAY,     TU703, -1,  5 },  /* 10h08 */
    { T_1005 + 3 * SIM_MIN_MS, M_GATE_REQUEST,     TU701, -1,  0 },  /* 10h08 */
    { T_1005 + 4 * SIM_MIN_MS, M_GATE_REQUEST,     TU703, -1,  0 },  /* 10h09 */
};
#define NS ((int)(sizeof SCRIPT / sizeof SCRIPT[0]))
static int burst = 0;            /* demandes de risque supplementaires (stress) */

/* ---------------------------------------------------------------------------
 *  9. T1 : surveillance des vols (PERIODIQUE, noeud A)
 * ------------------------------------------------------------------------- */
static void *t1_flight_monitor(void *arg) {
    (void)arg;
    struct timespec next = now_ts(), start, end;
    int si = 0;
    while (running) {
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL); /* reveil ABSOLU */
        start = now_ts();
        double jitter = ts_diff_ms(&start, &next);

        while (si < NS && now_rel_ms() >= SCRIPT[si].at_ms) {      /* messages recus */
            const script_t *e = &SCRIPT[si++];
            msg_t m = msg_new(e->type, "NODE_A");
            m.flight = e->flight; m.gate = e->gate; m.delay = e->delay;
            m.t_sched = t_start; ts_add_ms(&m.t_sched, e->at_ms);
            m.t_origin = now_ts();                                  /* reception T1 */
            log_msg("T1", "recoit", &m);

            if (e->type == M_GATE_REQUEST && e->flight == TU701 && burst > 0) {
                /* surcharge : d'autres vols demandent un calcul de risque en meme temps */
                for (int i = 0; i < burst; i++) {
                    msg_t r = msg_new(M_RISK_REQUEST, "NODE_C");
                    r.delay = 20; r.nb_conn = 35; r.tleft = 10; r.gate_dist = 450; r.sec_wait = 12;
                    r.t_origin = m.t_origin; r.t_sched = m.t_sched;
                    q_push(&q3, r);
                }
                log_info("T1", "(stress) %d demandes de risque supplementaires envoyees a T3", burst);
            }
            q_push(&q4, m);                                         /* vers noeud C */
        }
        busy_ms(T1_EXEC_MS);                                        /* travail de T1 */
        end = now_ts();
        record(&S[0], ts_diff_ms(&end, &start), ts_diff_ms(&end, &next), jitter);
        ts_add_ms(&next, 100);
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * 10. T2 : surveillance des files (PERIODIQUE, noeud A)
 * ------------------------------------------------------------------------- */
static void *t2_queue_monitor(void *arg) {
    (void)arg;
    struct timespec next = now_ts(), start, end;
    int alerted = 0;
    while (running) {
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        start = now_ts();
        double jitter = ts_diff_ms(&start, &next);

        int people = now_rel_ms() >= T_1005 + 2 * SIM_MIN_MS ? 120 : 20;  /* 10h07 */
        int wait   = people >= 120 ? 12 : 2;
        if (people >= QUEUE_THRESHOLD && !alerted) {
            alerted = 1;
            msg_t m = msg_new(M_QUEUE_ALERT, "NODE_A");
            m.queue = people; m.wait = wait; m.t_origin = start;
            log_msg("T2", "envoie", &m);
            q_push(&q4, m);
        }
        busy_ms(T2_EXEC_MS);
        end = now_ts();
        record(&S[1], ts_diff_ms(&end, &start), ts_diff_ms(&end, &next), jitter);
        ts_add_ms(&next, 500);
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * 11. T3 : prediction IA (SPORADIQUE, noeud B) : RISK_REQUEST -> RISK_RESULT
 *     Deux modes : modele de Malek via son serveur TCP (ia/risk_server.py),
 *     ou predict_risk() factice (30 ms) si le serveur n'est pas utilise.
 * ------------------------------------------------------------------------- */
static int ai_fd = -1;

static int ai_connect(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    return fd;
}

/* Envoie un RISK_REQUEST (1 ligne JSON) et lit le RISK_RESULT. -1 si erreur. */
static double ai_query(const msg_t *m) {
    char req[512], resp[1024];
    int n = snprintf(req, sizeof req,
        "{\"id\":%d,\"type\":\"RISK_REQUEST\",\"origin\":\"NODE_C\",\"timestamp\":%lld,"
        "\"payload\":{\"flight\":\"%s\",\"gate\":\"%s\",\"delay\":%d,\"nb_connections\":%d,"
        "\"time_left\":%d,\"gate_distance\":%d,\"security_wait\":%d}}\n",
        m->id, m->ts, m->flight >= 0 ? FN[m->flight] : "LOAD", m->gate >= 0 ? GN[m->gate] : "G15",
        m->delay, m->nb_conn, m->tleft, m->gate_dist, m->sec_wait);
    if (send(ai_fd, req, (size_t)n, 0) != n) return -1;
    size_t len = 0;
    while (len < sizeof resp - 1) {
        ssize_t r = recv(ai_fd, resp + len, sizeof resp - 1 - len, 0);
        if (r <= 0) return -1;
        len += (size_t)r; resp[len] = '\0';
        if (strchr(resp, '\n')) break;
    }
    char *p = strstr(resp, "\"risk\":");
    return p ? strtod(p + 7, NULL) : -1;
}

static void *t3_ai_predictor(void *arg) {
    (void)arg;
    msg_t m;
    while (q_pop(&q3, &m)) {
        struct timespec start = now_ts();
        if (m.flight >= 0) log_msg("T3", "recoit", &m);
        double risk = ai_fd >= 0 ? ai_query(&m) : -1;      /* modele de Malek (serveur TCP) */
        if (risk < 0)                                      /* mode factice, ou erreur du serveur */
            risk = predict_risk(m.delay, m.nb_conn, m.tleft, m.gate_dist, m.sec_wait);
        struct timespec end = now_ts();
        double resp = ts_diff_ms(&end, &m.t_enq);          /* attente + execution */
        record(&S[2], ts_diff_ms(&end, &start), resp, 0);

        msg_t r = msg_new(M_RISK_RESULT, "NODE_B");
        r.flight = m.flight; r.gate = m.gate; r.risk = risk;
        r.t_origin = m.t_origin; r.t_sched = m.t_sched;
        if (m.flight >= 0) {
            log_msg("T3", "envoie", &r);
            if (resp > 200) log_info("T3", "  -> DEADLINE MANQUEE (%.1f ms > 200 ms)", resp);
        }
        q_push(&q4, r);
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * 12. T4 : decisions et ressources (SPORADIQUE, noeud C)
 *     Machine a etats : ne bloque jamais en attendant T3.
 * ------------------------------------------------------------------------- */
typedef struct {
    int active, kind;           /* kind 0 = choix de porte, 1 = classement du vol */
    int expected, got, cand[NG]; double risk[NG];
    struct timespec origin, sched;
} pend_t;
static pend_t pend[NF];
static int sec_wait_now = 2;

static int nearest_free(int from, int exclude) {
    int best = -1;
    for (int g = 0; g < NG; g++)
        if (gate_is_free(g) && g != exclude &&
            (best < 0 || DIST[from][g] < DIST[from][best])) best = g;
    return best;
}

static void send_risk_request(int f, int g, struct timespec origin, struct timespec sched) {
    msg_t r = msg_new(M_RISK_REQUEST, "NODE_C");
    r.flight = f; r.gate = g; r.delay = F[f].delay; r.nb_conn = F[f].nb_conn;
    r.tleft = time_left(f); r.gate_dist = DIST[g][F[f].dep_gate]; r.sec_wait = sec_wait_now;
    r.t_origin = origin; r.t_sched = sched;
    log_msg("T4", "envoie", &r);
    q_push(&q3, r);
}

static void emit_decision(int f, int gate, int dflight, int dgate,
                          struct timespec origin, struct timespec sched, int measure) {
    msg_t d = msg_new(M_DECISION, "NODE_C");
    d.flight = f; d.gate = gate; d.disp_flight = dflight; d.disp_gate = dgate;
    log_msg("T4", "envoie", &d);
    if (measure) {
        struct timespec n = now_ts();
        pthread_mutex_lock(&stats_mtx);
        if (nlat < 16) LAT[nlat++] = (lat_t){f, ts_diff_ms(&n, &origin), ts_diff_ms(&n, &sched)};
        pthread_mutex_unlock(&stats_mtx);
        log_info("T4", "  latence msg recu par T1 -> DECISION = %.1f ms (critere < 500 ms)",
                 ts_diff_ms(&n, &origin));
    }
}

static void on_flight_delay(const msg_t *m) {
    int f = m->flight;
    F[f].delay = m->delay;
    busy_ms(T4_LIGHT_MS);
    log_info("T4", "etat mis a jour : %s retard %d min, marge time_left = %d min",
             FN[f], F[f].delay, F[f].has_conn ? time_left(f) : 0);
    if (F[f].has_conn && F[f].status == ST_UNKNOWN) {  /* classer le vol : urgent ou normal ? */
        pend[f] = (pend_t){.active = 1, .kind = 1, .expected = 1, .origin = m->t_origin, .sched = m->t_sched};
        send_risk_request(f, F[f].planned_gate, m->t_origin, m->t_sched);
    }
}

static void on_gate_request(const msg_t *m) {
    int f = m->flight; flight_t *fl = &F[f];
    int plan = fl->planned_gate, g = -1;

    if (owner_of(plan) == f) {                            /* garde sa porte prevue */
        busy_ms(T4_DECIDE_MS);
        log_info("T4", "%s garde sa porte prevue %s", FN[f], GN[plan]);
        emit_decision(f, plan, -1, -1, m->t_origin, m->t_sched, 1);
        return;
    }
    if (!fl->has_conn || fl->status != ST_URGENT) {       /* sans corresp. ou normal */
        if (!fl->has_conn) g = nearest_free(plan, -1);
        else {                                            /* minimise arrivee + depart */
            for (int c = 0; c < NG; c++) {
                if (!gate_is_free(c)) continue;
                if (g < 0 || DIST[plan][c] + DIST[c][fl->dep_gate] < DIST[plan][g] + DIST[g][fl->dep_gate]) g = c;
            }
        }
        if (g >= 0 && reserve_specific_gate(g, FN[f]) == g) fl->assigned = g;   /* module d'Emna */
        else g = -1;
        busy_ms(T4_DECIDE_MS);
        emit_decision(f, g, -1, -1, m->t_origin, m->t_sched, 1);
        return;
    }
    /* vol URGENT avec correspondance : portes libres + portes prevues de vols
     * NORMAUX SANS correspondance. Exclues : portes de vols avec corresp. ou urgents. */
    pend_t p = {.active = 1, .kind = 0, .origin = m->t_origin, .sched = m->t_sched};
    for (int c = 0; c < NG; c++) {
        int ok = 0;
        if (gate_is_free(c)) ok = 1;
        else if (!unavail[c]) {
            int o = owner_of(c);
            if (o >= 0 && o != f) ok = (!F[o].has_conn && F[o].status == ST_NORMAL);
        }
        if (ok) { p.cand[c] = 1; p.expected++; }
    }
    busy_ms(5);
    if (p.expected == 0) { emit_decision(f, -1, -1, -1, m->t_origin, m->t_sched, 1); return; }
    pend[f] = p;
    for (int c = 0; c < NG; c++) if (p.cand[c]) send_risk_request(f, c, m->t_origin, m->t_sched);
}

static void on_risk_result(const msg_t *m) {
    int f = m->flight;
    if (f < 0) { busy_ms(1); return; }                    /* resultat d'une demande de stress */
    pend_t *p = &pend[f];
    if (!p->active) { busy_ms(T4_LIGHT_MS); return; }
    p->risk[m->gate] = m->risk; p->got++;
    if (p->got < p->expected) { busy_ms(T4_LIGHT_MS); return; }   /* il manque des risques */
    p->active = 0;

    if (p->kind == 1) {                                   /* classement du vol */
        busy_ms(T4_LIGHT_MS);
        F[f].status = (F[f].delay > 0 && m->risk >= URGENT_THRESHOLD) ? ST_URGENT : ST_NORMAL;
        log_info("T4", "%s : risque %.2f -> vol %s", FN[f], m->risk,
                 F[f].status == ST_URGENT ? "URGENT" : "normal");
        return;
    }
    int best = -1;                                        /* risque minimal */
    for (int c = 0; c < NG; c++)
        if (p->cand[c] && (best < 0 || p->risk[c] < p->risk[best])) best = c;
    busy_ms(T4_DECIDE_MS);
    log_info("T4", "%s : risque minimal %.2f pour la porte %s", FN[f], p->risk[best], GN[best]);

    int dflight = -1, dgate = -1, ok = 0;
    int o = owner_of(best);
    if (o >= 0 && o != f) {                               /* porte prevue d'un vol normal sans corresp. */
        dgate = nearest_free(F[o].planned_gate, best);
        /* displace_gate (Emna) : deplace o vers dgate ET donne best a f, de facon atomique */
        if (dgate >= 0 && displace_gate(best, dgate, FN[f]) == 0) { dflight = o; F[o].assigned = dgate; ok = 1; }
    } else if (reserve_specific_gate(best, FN[f]) == best) ok = 1;

    if (!ok) { emit_decision(f, -1, -1, -1, p->origin, p->sched, 1); return; }
    int prev = F[f].planned_gate;                         /* libere l'ancienne porte si encore a lui */
    if (prev != best && owner_of(prev) == f) release_gate(prev);
    F[f].assigned = best;

    emit_decision(f, best, dflight, dflight >= 0 ? dgate : -1, p->origin, p->sched, 1);
    if (dflight >= 0) emit_decision(dflight, dgate, -1, -1, p->origin, p->sched, 0);
    log_info("T4", "DECISION {\"group\":\"%s-CORR\",\"route\":\"%s -> %s\"}  (noeud passagers)",
             FN[f], GN[best], GN[F[f].dep_gate]);
}

static void *t4_decision(void *arg) {
    (void)arg;
    msg_t m;
    while (q_pop(&q4, &m)) {
        struct timespec start = now_ts();
        if (m.type != M_RISK_RESULT || m.flight >= 0) log_msg("T4", "recoit", &m);
        switch (m.type) {
        case M_FLIGHT_DELAY:      on_flight_delay(&m); break;
        case M_GATE_UNAVAILABLE:
            gate_set_unavailable(m.gate); unavail[m.gate] = 1;          /* module d'Emna */
            busy_ms(T4_LIGHT_MS);
            log_info("T4", "etat mis a jour : porte %s indisponible", GN[m.gate]); break;
        case M_QUEUE_ALERT:
            sec_wait_now = m.wait; busy_ms(T4_LIGHT_MS);
            log_info("T4", "etat mis a jour : file de securite %d pers., attente %d min", m.queue, m.wait); break;
        case M_GATE_REQUEST:      on_gate_request(&m); break;
        case M_RISK_RESULT:       on_risk_result(&m); break;
        default: break;
        }
        struct timespec end = now_ts();
        record(&S[3], ts_diff_ms(&end, &start), ts_diff_ms(&end, &m.t_enq), 0);
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * 13. Resultats
 * ------------------------------------------------------------------------- */
static void print_summary(void) {
    long total_miss = 0;
    printf("\n================ RESULTATS (stress = %d) ================\n", burst);
    printf("%-4s %-4s %-11s %6s %6s %5s %9s %9s %9s %9s %7s\n", "Tache", "Noeud", "Type",
           "Per.", "Dead.", "Nb", "WCET(ms)", "Moy(ms)", "Rep.max", "Gigue max", "Manques");
    for (int i = 0; i < 4; i++) {
        stats_t *s = &S[i]; total_miss += s->misses;
        printf("%-4s %-4s %-11s %6.0f %6.0f %5ld %9.2f %9.2f %9.2f %9.2f %7ld\n", s->name, s->node,
               s->type, s->period_ms, s->deadline_ms, s->count, s->max_exec,
               s->count ? s->sum_exec / s->count : 0, s->max_resp, s->max_jitter, s->misses);
    }
    printf("WCET = pire temps d'execution observe ; Rep.max = pire temps de reponse (fin - activation).\n");

    double maxlat = 0;
    printf("\nLatence message recu par T1 -> DECISION emis par T4 :\n");
    for (int i = 0; i < nlat; i++) {
        printf("  %s : %.1f ms (depuis l'arrivee theorique du message : %.1f ms)\n",
               FN[LAT[i].flight], LAT[i].from_recv, LAT[i].from_sched);
        if (LAT[i].from_recv > maxlat) maxlat = LAT[i].from_recv;
    }
    printf("\nCritere de reussite (scenario, section 6) : latence < 500 ms et aucune deadline depassee\n");
    printf("  latence max = %.1f ms ; deadlines manquees = %ld  ->  %s\n", maxlat, total_miss,
           (maxlat < 500 && total_miss == 0) ? "CRITERE RESPECTE" : "CRITERE NON RESPECTE");

    int dup = 0;
    for (int a = 0; a < NF; a++) for (int b = a + 1; b < NF; b++) if (F[a].assigned == F[b].assigned) dup = 1;
    char o12[FLIGHT_ID_LEN], o15[FLIGHT_ID_LEN], o18[FLIGHT_ID_LEN], o20[FLIGHT_ID_LEN];
    printf("\nPortes attribuees : TU701=%s TU702=%s TU703=%s  (attendu : G18, G15, G20)\n",
           GN[F[TU701].assigned], GN[F[TU702].assigned], GN[F[TU703].assigned]);
    printf("Etat du module de synchronisation : G12=%s G15=%s G18=%s G20=%s\n",
           gate_owner(G12, o12, sizeof o12), gate_owner(G15, o15, sizeof o15),
           gate_owner(G18, o18, sizeof o18), gate_owner(G20, o20, sizeof o20));
    printf("Aucune porte reservee deux fois : %s\n", dup ? "NON (ERREUR)" : "oui");
    printf("Invariant du semaphore (gates_check_invariant) : %s\n", gates_check_invariant() ? "OK" : "VIOLE");
}

/* ---------------------------------------------------------------------------
 * 14. main
 * ------------------------------------------------------------------------- */
int main(int argc, char **argv) {
    int pin = 1, ai_port = 0;
    if (argc > 1) burst = atoi(argv[1]);
    if (burst < 0) burst = 0;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "multi") == 0) pin = 0;
        else if (strcmp(argv[i], "ai") == 0) ai_port = 5001;
        else if (strncmp(argv[i], "ai=", 3) == 0) ai_port = atoi(argv[i] + 3);
    }

    if (pin) {                                   /* processeur unique simule */
        cpu_set_t set; CPU_ZERO(&set); CPU_SET(0, &set);
        if (sched_setaffinity(0, sizeof set, &set) != 0) perror("sched_setaffinity (ignore)");
    }

    gates_init();                                /* module d'synchronisation */
    reserve_specific_gate(F[TU701].planned_gate, FN[TU701]);   /* planning : G12, G18, G20 reservees, */
    reserve_specific_gate(F[TU702].planned_gate, FN[TU702]);   /* seule G15 est libre                 */
    reserve_specific_gate(F[TU703].planned_gate, FN[TU703]);

    if (ai_port > 0) {
        ai_fd = ai_connect(ai_port);
        if (ai_fd < 0) fprintf(stderr, "Serveur IA injoignable sur le port %d : mode factice.\n"
                               "  (lancer avant :  cd ../ia && python3 risk_server.py --port %d)\n", ai_port, ai_port);
    }
    clock_gettime(CLOCK_MONOTONIC, &t_start);
    printf("AI Smart Airport - M3 : %d ms, stress=%d, %s, IA = %s\n\n", SIM_END_MS, burst,
           pin ? "1 CPU" : "multi-CPU", ai_fd >= 0 ? "modele IA (serveur TCP)" : "factice (30 ms)");

    pthread_t th[4];
    pthread_create(&th[0], NULL, t1_flight_monitor, NULL);
    pthread_create(&th[1], NULL, t2_queue_monitor,  NULL);
    pthread_create(&th[2], NULL, t3_ai_predictor,   NULL);
    pthread_create(&th[3], NULL, t4_decision,       NULL);

    struct timespec end_t = t_start; ts_add_ms(&end_t, SIM_END_MS);
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &end_t, NULL);

    running = 0;                                 /* arret propre */
    pthread_mutex_lock(&q3.m); pthread_cond_broadcast(&q3.c); pthread_mutex_unlock(&q3.m);
    pthread_mutex_lock(&q4.m); pthread_cond_broadcast(&q4.c); pthread_mutex_unlock(&q4.m);
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);

    print_summary();
    gates_destroy();
    if (ai_fd >= 0) close(ai_fd);
    return 0;
}
