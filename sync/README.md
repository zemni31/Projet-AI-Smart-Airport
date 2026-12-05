# Module `sync/` — Synchronisation des ressources aéroportuaires (M4)

Ce module gère l'accès concurrent aux ressources partagées du système d'exploitation aéroportuaire en C (POSIX `pthread` + `semaphore.h`) :
- **4 portes d'embarquement** (`G12`, `G15`, `G18`, `G20`) : protégées par un **sémaphore compteur** (`free_gates`, initialisé à 4) couplé à un **mutex par porte** (`gates[i].lock`).
- **5 navettes/bus de piste** : limitées par un **sémaphore compteur** initialisé à 5.

> **Choix d'architecture :** pour une ressource interchangeable (un bus quelconque), un sémaphore compteur suffit. Pour les portes, chaque vol doit connaître l'identifiant exact de sa porte : le sémaphore gère le blocage quand toutes les portes sont occupées, et le mutex par porte rend atomique la transition `GATE_FREE -> GATE_RESERVED` (suppression de la faille TOCTOU).

---

## 1. Interface publique (`sync/gates.h`)

Les portes sont indexées de `0` à `3` (`0 = G12`, `1 = G15`, `2 = G18`, `3 = G20`, `-1 = NONE`).

| Fonction | Rôle |
| --- | --- |
| `gates_init()` / `gates_destroy()` | Initialise / détruit les 4 portes, leurs mutex et `free_gates = 4`. |
| `reserve_gate(flight_id)` | Réserve une porte libre (bloquant si saturé). |
| `reserve_gate_timed(flight_id, timeout_ms)` | Attente bornée (`sem_timedwait`, ou `sem_trywait` si `<= 0`). |
| `reserve_specific_gate(gate_id, flight_id)` | Tente de réserver une porte précise sans bloquer. |
| `release_gate(gate_id)` | Libère une porte `GATE_RESERVED` et incrémente `free_gates` après le `unlock`. |
| `gate_set_unavailable(gate_id)` | Passe une porte (`GATE_FREE` ou `GATE_RESERVED`) en `GATE_UNAVAILABLE` en préservant l'invariant du sémaphore. |
| `displace_gate(target, fallback, urgent)` | Déplace atomiquement le vol de `target` vers `fallback` et attribue `target` à `urgent`. |
| `gate_owner(gate_id, buf, buf_len)` | Copie le propriétaire actuel de la porte sous mutex (thread-safe). |
| `gates_check_invariant()` | Vérifie au repos que `sem_getvalue(&free_gates) == nombre de portes GATE_FREE`. |

**Invariant garanti :** `valeur(free_gates) + threads en cours d'attribution = nombre de portes GATE_FREE`.

---

## 2. Résultats expérimentaux

### Portes : Expérience A (sans synchronisation) vs Expérience B (avec synchronisation)

Protocole : 500 rounds, 2 threads (`TU701`, `TU702`) lancés via `pthread_barrier_t`, `G12` et `G20` indisponibles, fenêtre de course de `200 µs` (`-DRACE_DELAY_US=200`).

| Métrique | Expérience A (sans sync) | Expérience B (avec sync) |
| --- | --- | --- |
| Rounds exécutés | 500 | 500 |
| Double allocations | **500 (100,0 %)** | **0 (0,0 %)** |
| Attributions valides (`{G15, G18}`) | 0 / 500 | **500 / 500** |
| Durée totale | 186,6 ms | 356,6 ms |

### Navettes : Sémaphore compteur (5 bus pour 12 groupes simultanés, trajet 20 ms)

| Métrique | Sans sémaphore | Avec sémaphore (`sem = 5`) |
| --- | --- | --- |
| Maximum simultané observé | 12 | **5** |
| Dépassements de capacité (`> 5`) | **7** | **0** |
| Durée totale | 20,9 ms (1 vague) | 61,0 ms (3 vagues : 5 + 5 + 2) |

### Attente bornée, interblocage et scénario complet

| Test | Attendu | Observé |
| --- | --- | --- |
| `test_timeout` — Cas 1 (timeout 100 ms, saturé) | `NONE` (~100 ms) | `NONE` en **100,2 ms** |
| `test_timeout` — Cas 2 (timeout 0 ms, saturé) | `NONE` (~0 ms) | `NONE` en **0,0 ms** |
| `test_timeout` — Cas 3 (libération à 50 ms, timeout 200 ms) | `G15` (~50 ms) | `G15` en **50,5 ms** |
| `test_timeout` — Cas 4 (500 rounds `displace` croisés) | `500/500 (0,-1)`, 0 violation | **500/500**, **0 violation**, **184,1 ms** |
| `test_scenario` — Scénario 10h06 → 10h09 + surcharge | `G12=NONE`, `G15=TU702`, `G18=TU701`, `G20=TU703`, `TU704=NONE` | **Conforme**, invariant **OK** à chaque étape |

---

## 3. Prévention de l'interblocage (conditions de Coffman)

| Condition de Coffman | Statut dans `sync/` |
| --- | --- |
| Exclusion mutuelle | Présente (une porte = un vol maximum). |
| Non-préemption | Présente (un mutex est libéré uniquement par son détenteur). |
| **Détention et attente (Hold & Wait)** | **Cassée dans `reserve_gate()`** : un thread ne verrouille jamais deux mutex simultanément. |
| **Attente circulaire** | **Cassée dans `displace_gate()`** : les deux verrous (`target`, `fallback`) sont toujours pris dans l'ordre croissant des indices (`min` puis `max`). |

*Règle côté sémaphore :* un thread qui détient déjà une porte ne fait jamais d'attente bloquante (`reserve_gate`) pour en demander une autre ; il passe par `reserve_gate_timed()` ou `displace_gate()` (basé sur `sem_trywait`).

---

## 4. Compilation et démonstration

```bash
cd sync
make demo      # compile (0 warning) et rejoue l'ensemble des expériences
make clean     # supprime les fichiers objets et binaires