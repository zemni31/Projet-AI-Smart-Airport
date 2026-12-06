# Module threads (M3) : threads POSIX et modélisation temps réel

Aligné sur le scénario et l'architecture (`docs/`), branché sur les modules
`sync/` et `ia/`.

## Rôle
Quatre threads POSIX représentant les tâches du scénario. Les nœuds A, B, C sont ici des threads
d'un même processus qui s'échangent des messages du **format commun** (id, type, origin, timestamp, payload).


| Tâche | Nœud | Type | Période | Deadline | C (scénario) | Critique |
|---|---|---|---|---|---|---|
| T1 surveillance des vols | A | périodique | 100 ms | 100 ms | 5 ms | oui |
| T2 surveillance des files | A | périodique | 500 ms | 500 ms | 10 ms | non |
| T3 prédiction IA | B | sporadique | n/a | 200 ms | 10 à 50 ms | oui |
| T4 décisions et ressources | C | sporadique | n/a | 100 ms | 20 ms | oui |

## Intégration
- **Portes** : `../sync/gates.c` . T4 utilise `reserve_specific_gate`, `displace_gate`,
  `gate_set_unavailable`, `gate_owner`, `gates_check_invariant`. Compilé avec `gates.c` par le Makefile.
- **Risque** : modèle IA via son serveur TCP `../ia/risk_server.py` (option `ai`).
  Sans serveur, `predict_risk()` factice (30 ms, valeurs du scénario).

## Compiler et lancer
```
make                 # compile avec ../sync/gates.c
./airport            # scénario nominal, IA factice (chronologie 10h05 à 10h09, 1 min = 1000 ms)
./airport 10         # + 10 demandes de risque simultanées (surcharge de T3)
./airport 10 multi   # idem sur plusieurs cœurs

# Avec le modèle (2 terminaux) :
cd ../ia && python3 risk_server.py --port 5001      # terminal 1
./airport 0 ai                                      # terminal 2 (ou ./airport 10 ai, ./airport 100 ai)
```
Linux ou  uniquement (`sched_setaffinity`, `clock_nanosleep`).

## Sorties
Journal des messages (FLIGHT_DELAY, GATE_UNAVAILABLE, QUEUE_ALERT, GATE_REQUEST, RISK_REQUEST,
RISK_RESULT, DECISION), tableau WCET / gigue / deadlines, latence message reçu par T1 -> DECISION émis par T4
(critère du scénario : < 500 ms), portes finales lues dans le module de synchronisation , invariant du sémaphore.

