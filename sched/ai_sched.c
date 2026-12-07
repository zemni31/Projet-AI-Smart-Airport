/* ===========================================================================
 *  Module ordonnancement intelligent (M6) : priorités guidées par l'IA
 *  Projet AI Smart Airport (Systèmes Temps Réel, INSAT)
 *
 *  Situation simulée : rafale d'événements « vol à traiter ». Pour chaque vol,
 *  le nœud C enchaîne trois traitements NON critiques :
 *      recherche de porte (8 ms) -> calcul de chemin (12 ms) -> notification (5 ms)
 *  pendant que les tâches CRITIQUES du système continuent :
 *      T1 surveillance des vols (C = 5, P = D = 100 ms)
 *      T4 décisions et ressources (C = 20, P = D = 100 ms)
 *
 *  Deux exécutions sont comparées :
 *    FIXE : les traitements de vols ont tous la même priorité fixe,
 *           servis dans l'ordre d'arrivée (FIFO) ;
 *    IA   : les traitements sont classés selon le risque prédit
 *           (>= 0,80 URGENT, 0,50 à 0,80 ÉLEVÉ, < 0,50 NORMAL) ; dans une classe,
 *           le risque le plus élevé d'abord, puis l'ordre d'arrivée.
 *  Règle de garantie : dans les DEUX cas, T1 et T4 restent au-dessus de tous les
 *  traitements de vols ; l'IA ne réordonne que la classe non critique.
 *
 *  Usage :
 *    ./ai_sched                 risques factices du sujet (TU701 0,87 ; TU703 0,65 ; TU702 0,20)
 *    ./ai_sched 5               + 5 vols normaux supplémentaires dans la rafale
 *    ./ai_sched 0 ai [port]     risques demandés au modèle (ia/risk_server.py) : pour un vol,
 *                               risque max sur ses portes candidates (règle « urgent » du nœud C)
 *    ./ai_sched 0 --csv out     écrit aussi la trace pour les figures
 * ========================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define MAXF   16
#define H      400                       /* horizon (ms) */
#define NPH    3

static const char  PHCH[NPH]  = {'p', 'c', 'n'};   /* lettre de chaque phase sur le chronogramme */
static const int   PHC[NPH]   = {8, 12, 5};

typedef struct { const char *name; int C, P; } crit_t;
static const crit_t CRIT[] = {{"T1_vols", 5, 100}, {"T4_decision", 20, 100}};
#define NC 2

typedef enum { URGENT, ELEVE, NORMAL } cls_t;
static const char *CN[] = {"URGENT", "ÉLEVÉ", "NORMAL"};
/* printf("%-*s") compte les octets : on corrige pour les lettres accentuées (UTF-8) */
static const char *padded(const char *s, int w) {
    static char buf[4][32]; static int k; char *b = buf[k++ & 3];
    int chars = 0; for (const char *p = s; *p; p++) if ((*p & 0xC0) != 0x80) chars++;
    snprintf(b, 32, "%s%*s", s, w > chars ? w - chars : 0, ""); return b;
}
static cls_t classify(double r) { return r >= 0.80 ? URGENT : r >= 0.50 ? ELEVE : NORMAL; }

typedef struct {
    char name[8];
    int arrival;                 /* ms, ordre d'arrivée dans la rafale              */
    double risk;
    /* entrées de predict_risk() pour le mode « ai » (contrat d'interface)         */
    int delay, nb_conn, tleft, gate_dist, sec_wait, has_conn;
    const char *g1, *g2;         /* portes candidates évaluées (g2 facultative)      */
    int gate_dist2;              /* distance de g2 à la porte de départ              */
} flight_t;

/* risque affiché : 4 décimales (une valeur proche d'un seuil reste lisible), « - » sans correspondance */
static const char *risk_str(const flight_t *f, int model) {
    static char buf[4][16]; static int k; char *b = buf[k++ & 3];
    if (model && !f->has_conn) snprintf(b, 16, "%6s", "-");
    else snprintf(b, 16, "%6.4f", f->risk);
    return b;
}

typedef struct {
    int done[MAXF][NPH];         /* instant de fin de chaque phase                  */
    int crit_rmax[NC], crit_miss[NC];
    char cpu[H];
    char ph[H];                  /* phase exécutée (p, c, n) à chaque tick           */
} run_t;

/* ----------------------------------------------------------- simulation */
static void simulate(const flight_t *F, int nf, int use_ai, run_t *R) {
    int phase[MAXF] = {0}, rem[MAXF];
    int crem[NC] = {0}, crel[NC] = {0};
    memset(R, 0, sizeof *R);
    for (int f = 0; f < nf; f++) rem[f] = PHC[0];

    for (int t = 0; t < H; t++) {
        /* tâches critiques : réveil + contrôle d'échéance (D = P) */
        for (int c = 0; c < NC; c++)
            if (t % CRIT[c].P == 0) {
                if (crem[c] > 0) R->crit_miss[c]++;
                crem[c] = CRIT[c].C; crel[c] = t;
            }
        /* 1. critiques d'abord (ordre RM, égalité -> T1 avant T4) */
        int c_run = -1;
        for (int c = 0; c < NC; c++) if (crem[c] > 0) { c_run = c; break; }
        if (c_run >= 0) {
            R->cpu[t] = c_run == 0 ? 'V' : 'D';
            if (--crem[c_run] == 0) {
                int r = t + 1 - crel[c_run];
                if (r > R->crit_rmax[c_run]) R->crit_rmax[c_run] = r;
            }
            continue;
        }
        /* 2. traitements de vols (non critiques) */
        int best = -1;
        for (int f = 0; f < nf; f++) {
            if (F[f].arrival > t || phase[f] >= NPH) continue;
            if (best < 0) { best = f; continue; }
            if (use_ai) {
                cls_t cf = classify(F[f].risk), cb = classify(F[best].risk);
                if (cf < cb || (cf == cb && (F[f].risk > F[best].risk ||
                    (F[f].risk == F[best].risk && F[f].arrival < F[best].arrival)))) best = f;
            } else if (F[f].arrival < F[best].arrival) best = f;
        }
        if (best < 0) { R->cpu[t] = '-'; continue; }
        R->cpu[t] = 'a' + best;
        R->ph[t]  = PHCH[phase[best]];
        if (--rem[best] == 0) {
            R->done[best][phase[best]] = t + 1;
            if (++phase[best] < NPH) rem[best] = PHC[phase[best]];
        }
    }
    for (int f = 0; f < nf; f++)
        if (phase[f] < NPH) { fprintf(stderr, "horizon trop court\n"); exit(1); }
}

/* --------------------------------------------- risque : factice ou modèle */
static double query_model(int port, const flight_t *f, const char *gate, int dist, int id) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    char req[512], resp[1024];
    int n = snprintf(req, sizeof req,
        "{\"id\":%d,\"type\":\"RISK_REQUEST\",\"origin\":\"NODE_C\",\"timestamp\":0,"
        "\"payload\":{\"flight\":\"%s\",\"gate\":\"%s\",\"delay\":%d,\"nb_connections\":%d,"
        "\"time_left\":%d,\"gate_distance\":%d,\"security_wait\":%d}}\n",
        id, f->name, gate, f->delay, f->nb_conn, f->tleft, dist, f->sec_wait);
    double risk = -1;
    if (send(fd, req, (size_t)n, 0) == n) {
        size_t len = 0;
        while (len < sizeof resp - 1) {
            ssize_t r = recv(fd, resp + len, sizeof resp - 1 - len, 0);
            if (r <= 0) break;
            len += (size_t)r; resp[len] = '\0';
            if (strchr(resp, '\n')) break;
        }
        char *p = strstr(resp, "\"risk\":");
        if (p) risk = strtod(p + 7, NULL);
    }
    close(fd);
    return risk;
}

/* ------------------------------------------------------------ affichage */
static void print_gantt(const flight_t *F, int nf, const run_t *R, const char *title) {
    int end = 0;
    for (int f = 0; f < nf; f++) if (R->done[f][NPH - 1] > end) end = R->done[f][NPH - 1];
    end = (end + 9) / 10 * 10;
    printf("\n  %s (0 à %d ms)\n    %-6s", title, end, "t");
    for (int t = 0; t < end; t += 10) printf("%-10d", t);
    printf("\n    %-6s", "CPU");
    for (int t = 0; t < end; t++) putchar(R->cpu[t]);
    printf("\n");
    for (int f = 0; f < nf; f++) {
        printf("    %-6s", F[f].name);
        for (int t = 0; t < end; t++) putchar(R->cpu[t] == 'a' + f ? R->ph[t] : '.');
        printf("\n");
    }
}

int main(int argc, char **argv) {
    int extra = 0, use_model = 0, port = 5001;
    const char *csv = NULL;
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "ai")) { use_model = 1; if (a + 1 < argc && atoi(argv[a + 1]) > 0) port = atoi(argv[++a]); }
        else if (!strcmp(argv[a], "--csv") && a + 1 < argc) csv = argv[++a];
        else extra = atoi(argv[a]);
    }
    if (extra < 0 || extra > MAXF - 3) { fprintf(stderr, "0 <= vols supplémentaires <= %d\n", MAXF - 3); return 1; }

    /* Ordre d'arrivée dans la rafale : TU702, [vols supplémentaires], TU703, TU701.
     * TU701 arrive en dernier : c'est le cas où la FIFO lui est la plus défavorable. */
    flight_t F[MAXF]; int nf = 0;
    F[nf++] = (flight_t){"TU702", 0, 0.20, 0, 0, 0, 0, 0, 0, NULL, NULL, 0};
    for (int k = 0; k < extra; k++) {
        F[nf] = (flight_t){"", 0, 0.20, 0, 0, 0, 0, 0, 0, NULL, NULL, 0};
        snprintf(F[nf].name, sizeof F[nf].name, "X%02d", k + 1);
        F[nf].arrival = nf; nf++;
    }
    F[nf] = (flight_t){"TU703", 0, 0.65, 5, 30, 25, 450, 12, 1, "G20", NULL, 0}; F[nf].arrival = nf; nf++;
    F[nf] = (flight_t){"TU701", 0, 0.87, 20, 35, 10, 450, 12, 1, "G15", "G18", 250}; F[nf].arrival = nf; nf++;

    const char *source = "valeurs factices du sujet";
    if (use_model) {
        int ok = 1;
        for (int f = 0; f < nf; f++) {
            if (!F[f].has_conn) { F[f].risk = 0.0; continue; }  /* sans correspondance : pas d'appel à l'IA */
            double r = query_model(port, &F[f], F[f].g1, F[f].gate_dist, 1000 + 2 * f);
            if (r >= 0 && F[f].g2) {
                double r2 = query_model(port, &F[f], F[f].g2, F[f].gate_dist2, 1001 + 2 * f);
                if (r2 < 0) r = -1; else if (r2 > r) r = r2;
            }
            if (r < 0) { ok = 0; break; }
            F[f].risk = r;
        }
        source = ok ? "modèle IA (ia/risk_server.py)" : "serveur IA injoignable : valeurs factices";
    }

    printf("==================================================================\n");
    printf(" M6 : ordonnancement guidé par l'IA (rafale de %d vols)\n", nf);
    printf("==================================================================\n");
    printf("  Risques : %s\n\n  %-6s %s %6s   %s\n", source, "Vol", padded("arrivée", 9), "risque", "classe");
    for (int f = 0; f < nf; f++)
        printf("  %-6s %6d ms %s   %s\n", F[f].name, F[f].arrival, risk_str(&F[f], use_model), padded(CN[classify(F[f].risk)], 8));
    printf("\n  Traitements par vol : porte %d ms -> chemin %d ms -> notification %d ms\n", PHC[0], PHC[1], PHC[2]);
    printf("  Tâches critiques (toujours prioritaires) : T1_vols C=5 P=D=100, T4_decision C=20 P=D=100\n");

    static run_t Rf, Ri;
    simulate(F, nf, 0, &Rf);
    simulate(F, nf, 1, &Ri);

    print_gantt(F, nf, &Rf, "FIXE (FIFO)");
    print_gantt(F, nf, &Ri, "IA (classe de risque, puis FIFO)");
    printf("    CPU : V = T1_vols, D = T4_decision, a,b,c… = vols dans l'ordre du tableau, - libre\n"
           "    vols : p = recherche de porte, c = calcul de chemin, n = notification\n");

    printf("\n  Temps de réponse depuis l'arrivée du vol (ms)\n");
    printf("  %-6s %6s  %-7s | %-20s | %-20s | %s\n", "", "", "", "FIXE (FIFO)", "IA", "notification");
    printf("  %-6s %6s  %-7s | %6s %6s %6s | %6s %6s %6s | %s\n", "Vol", "risque", "classe",
           "porte", "chemin", "notif", "porte", "chemin", "notif", "IA - FIXE");
    for (int f = 0; f < nf; f++) {
        int a = F[f].arrival;
        printf("  %-6s %s  %s | %6d %6d %6d | %6d %6d %6d | %+d ms\n",
               F[f].name, risk_str(&F[f], use_model), padded(CN[classify(F[f].risk)], 7),
               Rf.done[f][0] - a, Rf.done[f][1] - a, Rf.done[f][2] - a,
               Ri.done[f][0] - a, Ri.done[f][1] - a, Ri.done[f][2] - a,
               Ri.done[f][2] - Rf.done[f][2]);
    }
    printf("\n  Garantie des tâches critiques sur [0, %d[ ms\n", H);
    printf("  %s %5s | %-17s | %-17s\n", padded("Tâche", 12), "D", "FIXE Rmax / dép.", "IA Rmax / dép.");
    for (int c = 0; c < NC; c++)
        printf("  %-12s %5d | %8d / %-5d | %8d / %-5d\n", CRIT[c].name, CRIT[c].P,
               Rf.crit_rmax[c], Rf.crit_miss[c], Ri.crit_rmax[c], Ri.crit_miss[c]);
    int same = 1;
    for (int c = 0; c < NC; c++) if (Rf.crit_rmax[c] != Ri.crit_rmax[c] || Ri.crit_miss[c]) same = 0;
    printf("  -> %s\n", same ? "identiques : la priorité IA ne touche pas aux tâches critiques"
                             : "ATTENTION : les tâches critiques sont affectées");

    if (csv) {
        char path[512]; snprintf(path, sizeof path, "%s/ai_sched.csv", csv);
        FILE *fp = fopen(path, "w");
        if (fp) {
            fprintf(fp, "flight,risk,class,arrival,mode,porte,chemin,notif\n");
            for (int f = 0; f < nf; f++)
                for (int m = 0; m < 2; m++) {
                    const run_t *R = m ? &Ri : &Rf;
                    fprintf(fp, "%s,%.3f,%s,%d,%s,%d,%d,%d\n", F[f].name, F[f].risk, CN[classify(F[f].risk)],
                            F[f].arrival, m ? "IA" : "FIXE", R->done[f][0] - F[f].arrival,
                            R->done[f][1] - F[f].arrival, R->done[f][2] - F[f].arrival);
                }
            fclose(fp);
        }
        snprintf(path, sizeof path, "%s/ai_trace.csv", csv);
        fp = fopen(path, "w");
        if (fp) {
            fprintf(fp, "mode,t,cpu\n");
            for (int m = 0; m < 2; m++)
                for (int t = 0; t < 150; t++) {
                    char c = (m ? Ri : Rf).cpu[t];
                    fprintf(fp, "%s,%d,%s\n", m ? "IA" : "FIXE", t,
                            c == 'V' ? "T1_vols" : c == 'D' ? "T4_decision" : c == '-' ? "idle" : F[c - 'a'].name);
                }
            fclose(fp);
        }
    }
    return 0;
}
