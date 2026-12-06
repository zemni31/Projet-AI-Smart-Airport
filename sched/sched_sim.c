/* ===========================================================================
 *  Module ordonnancement (M5) : simulateur RM / DM / EDF
 *  Projet AI Smart Airport (Systèmes Temps Réel, INSAT)
 *
 *  Simulation à temps discret (1 tick = 1 ms, sauf balayage de charge :
 *  1 tick = 0,1 ms), monoprocesseur, préemptif.
 *
 *  Hypothèses du modèle :
 *    - tâches périodiques (ou sporadiques modélisées à leur période minimale),
 *      réveil à O + k.P, échéance absolue = réveil + D ;
 *    - un travail qui dépasse son échéance N'EST PAS abandonné : il continue
 *      à s'exécuter (c'est ce qui permet d'observer l'effet domino d'EDF) ;
 *    - égalités : RM/DM départagés par l'ordre de déclaration (T1 avant T2…),
 *      EDF départagé de même lorsque deux échéances absolues sont égales.
 *
 *  Usage :
 *    ./sched_sim                      tous les scénarios
 *    ./sched_sim base | dm | surcharge | charge | aeroport
 *    ./sched_sim <scenario> --csv out  écrit aussi les traces pour les figures
 * ========================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAXT    8          /* tâches max                        */
#define MAXJ    64         /* travaux en attente max par tâche  */
#define MAXH    20000      /* horizon max (ticks)               */

typedef enum { RM, DM, EDF, NPOL } policy_t;
static const char *PN[NPOL] = {"RM", "DM", "EDF"};

typedef struct {
    const char *name;
    int C, P, D, O;        /* capacité, période, échéance relative, décalage */
} task_t;

typedef struct { int rel, rem, absd, missed; } job_t;

typedef struct {
    int released, evaluated, missed, completed;
    double sum_r; int max_r;
} tstat_t;

typedef struct {
    tstat_t st[MAXT];
    int run[MAXH];         /* tâche exécutée à chaque tick (-1 = processeur libre) */
    int miss_t[512], miss_k[512], nmiss;   /* journal des dépassements           */
} result_t;

/* --------------------------------------------------------------- outils */
static long gcd(long a, long b) { while (b) { long t = a % b; a = b; b = t; } return a; }
static long hyperperiod(const task_t *T, int n) {
    long h = 1;
    for (int i = 0; i < n; i++) h = h / gcd(h, T[i].P) * T[i].P;
    return h;
}
static double util(const task_t *T, int n) {
    double u = 0; for (int i = 0; i < n; i++) u += (double)T[i].C / T[i].P; return u;
}

/* ordre de priorité fixe : prio[i] = rang (0 = plus prioritaire) */
static void fixed_order(const task_t *T, int n, policy_t p, int *order) {
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            int a = order[i], b = order[j];
            int ka = (p == RM) ? T[a].P : T[a].D, kb = (p == RM) ? T[b].P : T[b].D;
            if (kb < ka || (kb == ka && b < a)) { order[i] = b; order[j] = a; }
        }
}

/* -------------------------------------------------------- simulation */
static void simulate(const task_t *T, int n, policy_t pol, int H, result_t *R) {
    job_t q[MAXT][MAXJ]; int head[MAXT] = {0}, cnt[MAXT] = {0};
    int rank[MAXT], order[MAXT];
    memset(R, 0, sizeof *R);
    if (pol != EDF) { fixed_order(T, n, pol, order); for (int i = 0; i < n; i++) rank[order[i]] = i; }

    for (int t = 0; t <= H; t++) {
        /* 1. réveils (le tick H ne sert qu'au contrôle des échéances) */
        for (int i = 0; i < n && t < H; i++)
            if (t >= T[i].O && (t - T[i].O) % T[i].P == 0) {
                if (cnt[i] == MAXJ) { fprintf(stderr, "file pleine (%s)\n", T[i].name); exit(1); }
                job_t *j = &q[i][(head[i] + cnt[i]++) % MAXJ];
                j->rel = t; j->rem = T[i].C; j->absd = t + T[i].D; j->missed = 0;
                R->st[i].released++;
            }
        /* 2. échéances atteintes par un travail non terminé */
        for (int i = 0; i < n; i++)
            for (int k = 0; k < cnt[i]; k++) {
                job_t *j = &q[i][(head[i] + k) % MAXJ];
                if (j->absd == t && !j->missed) {
                    j->missed = 1;
                    if (R->nmiss < 512) { R->miss_t[R->nmiss] = t; R->miss_k[R->nmiss++] = i; }
                }
            }
        if (t == H) break;
        /* 3. élection */
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!cnt[i]) continue;
            if (best < 0) { best = i; continue; }
            if (pol == EDF) {
                int di = q[i][head[i]].absd, db = q[best][head[best]].absd;
                if (di < db) best = i;            /* égalité : garde le plus petit indice */
            } else if (rank[i] < rank[best]) best = i;
        }
        R->run[t] = best;
        if (best < 0) continue;
        /* 4. exécution d'un tick */
        job_t *j = &q[best][head[best]];
        if (--j->rem == 0) {
            int r = t + 1 - j->rel;
            tstat_t *s = &R->st[best];
            s->completed++; s->sum_r += r; if (r > s->max_r) s->max_r = r;
            head[best] = (head[best] + 1) % MAXJ; cnt[best]--;
        }
    }
    /* travaux évalués = échéance <= horizon ; dépassements = flag posé */
    for (int i = 0; i < n; i++) {
        int ev = 0;
        for (int t = T[i].O; t + T[i].D <= H; t += T[i].P) ev++;
        R->st[i].evaluated = ev;
    }
    for (int k = 0; k < R->nmiss; k++) R->st[R->miss_k[k]].missed++;
}

/* ---------------------------------------------------- tests analytiques */
/* Joseph & Pandya : -1 si divergence (R > horizon de garde) */
static int rta(const task_t *T, const int *order, int pos) {
    int i = order[pos], w = T[i].C, guard = 100 * T[i].D + 1000;
    for (;;) {
        int nw = T[i].C;
        for (int k = 0; k < pos; k++) { int j = order[k]; nw += (int)ceil((double)w / T[j].P) * T[j].C; }
        if (nw == w) return w;
        if (nw > guard) return -1;
        w = nw;
    }
}

/* EDF, test de la demande processeur : h(L) = Σ max(0, ⌊(L - D_i)/P_i⌋ + 1)·C_i ≤ L */
static int edf_dbf_ok(const task_t *T, int n, long *fail_L) {
    long Lmax = hyperperiod(T, n); int dmax = 0;
    for (int i = 0; i < n; i++) if (T[i].D > dmax) dmax = T[i].D;
    Lmax += dmax;
    for (long L = 1; L <= Lmax; L++) {
        long h = 0;
        for (int i = 0; i < n; i++) if (L >= T[i].D) h += ((L - T[i].D) / T[i].P + 1) * T[i].C;
        if (h > L) { *fail_L = L; return 0; }
    }
    return 1;
}

static void print_tasks(const task_t *T, int n) {
    printf("  %-14s %5s %5s %5s %5s %7s\n", "Tâche", "C", "P", "D", "O", "C/P");
    for (int i = 0; i < n; i++)
        printf("  %-14s %5d %5d %5d %5d %7.3f\n", T[i].name, T[i].C, T[i].P, T[i].D, T[i].O,
               (double)T[i].C / T[i].P);
}

static void analyse(const task_t *T, int n) {
    double U = util(T, n), ll = n * (pow(2.0, 1.0 / n) - 1);
    int dconst = 1; for (int i = 0; i < n; i++) if (T[i].D != T[i].P) dconst = 0;
    printf("\n  Tests d'ordonnançabilité\n");
    printf("  U = %.3f   borne Liu & Layland n(2^(1/n)-1) = %.3f  ->  RM %s\n", U, ll,
           U <= ll ? "garanti (condition suffisante)" : "non concluant par la borne");
    for (policy_t p = RM; p <= DM; p++) {
        int order[MAXT]; fixed_order(T, n, p, order);
        printf("  %s, temps de réponse (Joseph & Pandya) :", PN[p]);
        int ok = 1;
        for (int k = 0; k < n; k++) {
            int r = rta(T, order, k), i = order[k];
            if (r < 0) printf("  %s=diverge", T[i].name), ok = 0;
            else { printf("  %s=%d%s", T[i].name, r, r <= T[i].D ? "" : "(>D)"); if (r > T[i].D) ok = 0; }
        }
        printf("  ->  %s\n", ok ? "ordonnançable" : "NON ordonnançable");
    }
    long Lf = 0;
    if (dconst) printf("  EDF : U = %.3f %s 1  ->  %s\n", U, U <= 1 ? "<=" : ">",
                       U <= 1 ? "ordonnançable (CNS)" : "NON ordonnançable");
    else {
        int ok = edf_dbf_ok(T, n, &Lf);
        if (ok) printf("  EDF : D<P, test de la demande h(L) <= L vérifié  ->  ordonnançable\n");
        else    printf("  EDF : D<P, demande h(%ld) > %ld  ->  NON ordonnançable\n", Lf, Lf);
    }
}

/* ------------------------------------------------------------ affichages */
static void gantt(const task_t *T, int n, const result_t *R, int H) {
    printf("    %-10s", "t (ms)");
    for (int t = 0; t < H; t += 10) printf("%-10d", t);
    printf("\n");
    for (int i = 0; i < n; i++) {
        printf("    %-10s", T[i].name);
        for (int t = 0; t < H; t++) {
            char c = R->run[t] == i ? '#' : '.';
            int is_rel = t >= T[i].O && (t - T[i].O) % T[i].P == 0;
            if (R->run[t] != i && is_rel) c = '^';           /* réveil sans exécution */
            for (int k = 0; k < R->nmiss; k++)
                if (R->miss_k[k] == i && R->miss_t[k] == t) c = 'X';
            putchar(c);
        }
        printf("\n");
    }
    printf("    %-10s", "CPU");
    for (int t = 0; t < H; t++) putchar(R->run[t] < 0 ? '-' : '1' + R->run[t]);
    printf("\n    # exécution   ^ réveil   X échéance dépassée   CPU : numéro de la tâche, - libre\n");
}

static void stats_line(int n, const result_t *R, policy_t p) {
    int ev = 0, mi = 0;
    for (int i = 0; i < n; i++) { ev += R->st[i].evaluated; mi += R->st[i].missed; }
    printf("  %-4s", PN[p]);
    for (int i = 0; i < n; i++) {
        const tstat_t *s = &R->st[i];
        double pct = s->evaluated ? 100.0 * (s->evaluated - s->missed) / s->evaluated : 100;
        if (s->completed) printf(" | %3.0f%% %5.1f %4d", pct, s->sum_r / s->completed, s->max_r);
        else              printf(" | %3.0f%% %5s %4s", pct, "-", "-");
    }
    printf(" | %3.0f%% (%d/%d)\n", ev ? 100.0 * (ev - mi) / ev : 100, ev - mi, ev);
}

static void table(const task_t *T, int n, result_t *Rs) {
    printf("\n  Tableau comparatif (%% échéances respectées, temps de réponse moyen, max en ms)\n  %-4s", "");
    for (int i = 0; i < n; i++) printf(" | %-15s", T[i].name);
    printf(" | %s\n  %-4s", "Global", "");
    for (int i = 0; i < n; i++) printf(" | %4s %5s %4s", "ok", "Rmoy", "Rmax");
    printf(" |\n");
    for (policy_t p = RM; p < NPOL; p++) stats_line(n, &Rs[p], p);
}

static void misses(const task_t *T, const result_t *R, policy_t p) {
    if (!R->nmiss) { printf("    %s : aucun dépassement\n", PN[p]); return; }
    printf("    %s : %d dépassement(s) :", PN[p], R->nmiss);
    for (int k = 0; k < R->nmiss && k < 12; k++) printf(" %s@%d", T[R->miss_k[k]].name, R->miss_t[k]);
    if (R->nmiss > 12) printf(" …");
    printf("\n");
}

static void write_csv(const char *dir, const char *scen, const task_t *T, int n, result_t *Rs, int H) {
    if (!dir) return;
    char path[512]; snprintf(path, sizeof path, "%s/trace_%s.csv", dir, scen);
    FILE *f = fopen(path, "w"); if (!f) { perror(path); return; }
    fprintf(f, "policy,t,task\n");
    for (policy_t p = RM; p < NPOL; p++)
        for (int t = 0; t < H; t++) fprintf(f, "%s,%d,%s\n", PN[p], t, Rs[p].run[t] < 0 ? "idle" : T[Rs[p].run[t]].name);
    fclose(f);
    snprintf(path, sizeof path, "%s/tasks_%s.csv", dir, scen);
    f = fopen(path, "w"); if (!f) return;
    fprintf(f, "task,C,P,D,O\n");
    for (int i = 0; i < n; i++) fprintf(f, "%s,%d,%d,%d,%d\n", T[i].name, T[i].C, T[i].P, T[i].D, T[i].O);
    fclose(f);
    snprintf(path, sizeof path, "%s/misses_%s.csv", dir, scen);
    f = fopen(path, "w"); if (!f) return;
    fprintf(f, "policy,t,task\n");
    for (policy_t p = RM; p < NPOL; p++)
        for (int k = 0; k < Rs[p].nmiss; k++) fprintf(f, "%s,%d,%s\n", PN[p], Rs[p].miss_t[k], T[Rs[p].miss_k[k]].name);
    fclose(f);
}

static void run_scenario(const char *key, const char *title, const task_t *T, int n, int H,
                         int show_gantt, const char *csv) {
    static result_t Rs[NPOL];
    printf("\n==================================================================\n");
    printf(" Scénario « %s » : %s\n", key, title);
    printf("==================================================================\n");
    print_tasks(T, n);
    analyse(T, n);
    for (policy_t p = RM; p < NPOL; p++) simulate(T, n, p, H, &Rs[p]);
    printf("\n  Simulation sur [0, %d[ ms\n", H);
    for (policy_t p = RM; p < NPOL; p++) {
        if (show_gantt) { printf("\n  %s\n", PN[p]); gantt(T, n, &Rs[p], H); }
    }
    printf("\n  Dépassements d'échéance\n");
    for (policy_t p = RM; p < NPOL; p++) misses(T, &Rs[p], p);
    table(T, n, Rs);
    write_csv(csv, key, T, n, Rs, H);
}

/* ------------------------------------------------------------ scénarios */
/* Exemple analysable à la main (énoncé M5) */
static const task_t BASE[] = {
    {"T1", 5, 20, 20, 0}, {"T2", 10, 50, 50, 0}, {"T3", 20, 100, 100, 0}};

/* Même exemple, échéance de T3 réduite à 35 ms : RM et DM ne coïncident plus */
static const task_t DMEX[] = {
    {"T1", 5, 20, 20, 0}, {"T2", 10, 50, 50, 0}, {"T3", 20, 100, 35, 0}};

/* Surcharge : rafale d'événements simultanés (tâche T4 ajoutée) -> U > 1 */
static const task_t OVER[] = {
    {"T1", 5, 20, 20, 0}, {"T2", 10, 50, 50, 0}, {"T3", 20, 100, 100, 0}, {"T4", 12, 25, 25, 0}};

/* Tâches du scénario aéroport (M3) ; sporadiques prises à leur intervalle
 * minimal = deadline, C de T3 = pire cas du scénario (50 ms)            */
static const task_t AIRPORT[] = {
    {"T1_vols", 5, 100, 100, 0}, {"T4_decision", 20, 100, 100, 0},
    {"T3_IA", 50, 200, 200, 0},  {"T2_files", 10, 500, 500, 0}};

/* Balayage de charge : facteur k appliqué à tous les C (pas de 0,1 ms) */
static void load_sweep(const char *csv) {
    printf("\n==================================================================\n");
    printf(" Scénario « charge » : facteur k appliqué aux C de l'exemple de base\n");
    printf(" (résolution 0,1 ms, horizon 1000 ms, %% d'échéances respectées)\n");
    printf("==================================================================\n");
    printf("  %4s %6s |", "k", "U");
    for (policy_t p = RM; p < NPOL; p++) printf(" %-22s|", PN[p]);
    printf("\n  %4s %6s |", "", "");
    for (policy_t p = RM; p < NPOL; p++) printf(" %5s %5s %5s %4s |", "T1", "T2", "T3", "tot");
    printf("\n");
    FILE *f = NULL;
    if (csv) { char path[512]; snprintf(path, sizeof path, "%s/charge.csv", csv); f = fopen(path, "w");
               if (f) fprintf(f, "k,U,policy,T1,T2,T3,global\n"); }
    static result_t R;
    for (int kk = 6; kk <= 20; kk++) {
        double k = kk / 10.0;
        task_t T[3];
        for (int i = 0; i < 3; i++) {
            T[i] = BASE[i];
            T[i].C = (int)lround(BASE[i].C * 10 * k);
            T[i].P *= 10; T[i].D *= 10;
        }
        printf("  %4.1f %6.3f |", k, util(T, 3));
        for (policy_t p = RM; p < NPOL; p++) {
            simulate(T, 3, p, 10000, &R);
            int ev = 0, mi = 0; double pc[3];
            for (int i = 0; i < 3; i++) {
                ev += R.st[i].evaluated; mi += R.st[i].missed;
                pc[i] = 100.0 * (R.st[i].evaluated - R.st[i].missed) / R.st[i].evaluated;
            }
            double g = 100.0 * (ev - mi) / ev;
            printf(" %4.0f%% %4.0f%% %4.0f%% %3.0f%% |", pc[0], pc[1], pc[2], g);
            if (f) fprintf(f, "%.1f,%.4f,%s,%.2f,%.2f,%.2f,%.2f\n", k, util(T, 3), PN[p], pc[0], pc[1], pc[2], g);
        }
        printf("\n");
    }
    if (f) fclose(f);
}

int main(int argc, char **argv) {
    const char *scen = "all", *csv = NULL;
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--csv") && a + 1 < argc) csv = argv[++a];
        else scen = argv[a];
    }
    int all = !strcmp(scen, "all"), done = 0;
    if (all || !strcmp(scen, "base"))
        run_scenario("base", "exemple de l'énoncé, hyperpériode 100 ms", BASE, 3, 100, 1, csv), done = 1;
    if (all || !strcmp(scen, "dm"))
        run_scenario("dm", "T3 avec D = 35 < P : RM et DM diffèrent", DMEX, 3, 100, 1, csv), done = 1;
    if (all || !strcmp(scen, "surcharge"))
        run_scenario("surcharge", "rafale d'événements (T4 ajoutée), U = 1,13 > 1", OVER, 4, 200, 1, csv), done = 1;
    if (all || !strcmp(scen, "charge")) load_sweep(csv), done = 1;
    if (all || !strcmp(scen, "aeroport"))
        run_scenario("aeroport", "tâches T1-T4 du système (paramètres M3)", AIRPORT, 4, 1000, 0, csv), done = 1;
    if (!done) {
        fprintf(stderr, "usage : %s [all|base|dm|surcharge|charge|aeroport] [--csv dossier]\n", argv[0]);
        return 1;
    }
    return 0;
}
