# Module ordonnancement (M5, M6) : RM / DM / EDF et ordonnancement guidé par l'IA

Ferdawes. Module autonome, sans dépendance aux autres dossiers. Le mode `ai` de `ai_sched` peut, en option, interroger le nœud B de `ia/`.

## Contenu
| Fichier | Rôle |
|---|---|
| `sched_sim.c` | **M5** : simulateur RM / DM / EDF, tests d'ordonnançabilité, chronogrammes, dépassements, surcharge, tableau comparatif |
| `ai_sched.c` | **M6** : priorités guidées par le risque IA, comparaison priorités fixes / IA, contrôle des tâches critiques |
| `plot_sched.py` | Figures PNG pour le rapport (à partir des CSV) |
| `results/` | Sorties texte, CSV et figures produites par `make results` |

## Compiler et lancer
```
make                      # compile sched_sim et ai_sched
./sched_sim               # tous les scénarios M5
./sched_sim base          # un seul scénario : base | dm | surcharge | charge | aeroport
./ai_sched                # M6, risques factices du sujet
./ai_sched 5              # M6, + 5 vols normaux dans la rafale
make results              # sorties + CSV + figures dans results/ (matplotlib requis)

# M6 avec le modèle de Malek (2 terminaux)
cd ../ia && python3 risk_server.py --port 5001
./ai_sched 0 ai 5001
```

## Interface (contrat de la section 3)
Entrée : liste de tâches `{nom, C (WCET), P (période), D (échéance), O (décalage)}` et, pour M6, le risque IA de chaque vol.
Sortie : ordre d'exécution tick par tick (chronogramme), dépassements d'échéance (`tâche@instant`), temps de réponse.

## Modèle de simulation
- 1 tick = 1 ms (0,1 ms pour le balayage de charge), monoprocesseur, préemptif.
- Réveils à `O + k·P`, échéance absolue = réveil + D.
- Un travail en retard **n'est pas abandonné**, il continue à s'exécuter. C'est ce qui fait apparaître l'effet domino d'EDF.
- Égalités : RM/DM départagés par l'ordre de déclaration ; EDF aussi, à échéance absolue égale.

## M5 : résultats

### Exemple de base (T1 = 5/20, T2 = 10/50, T3 = 20/100, D = P)
| Test | Résultat |
|---|---|
| U | 0,25 + 0,20 + 0,20 = **0,65** |
| Liu et Layland, n = 3 | 3(2^(1/3) − 1) = 0,780 ≥ 0,65 : **RM garanti** |
| Temps de réponse RM = DM | R1 = 5, R2 = 5 + 10 = **15**, R3 : 20 → 35 → **40** (point fixe) |
| EDF | U = 0,65 ≤ 1 : **ordonnançable** |

Les trois politiques produisent ici **le même chronogramme** (`results/gantt_base.png`). D = P, donc DM = RM. Sur cet exemple, l'échéance absolue la plus proche est aussi toujours celle de la tâche de plus courte période.

### RM et DM diffèrent (D3 = 35 < P3)
| | T1 | T2 | T3 | Verdict |
|---|---|---|---|---|
| RM (T1 > T2 > T3) | 5 | 15 | **40 > 35** | T3 dépasse à t = 35 |
| DM (T1 > T3 > T2) | 5 | 40 | 30 | toutes les échéances tenues |
| EDF | 10 | 40 | 25 | toutes les échéances tenues |

DM est optimal parmi les priorités fixes lorsque D < P : RM échoue alors que DM réussit (`results/gantt_dm.png`).

### Surcharge : rafale d'événements (T4 = 12/25 ajoutée, U = 1,13)
| | T1 | T2 | T3 | T4 | Global |
|---|---|---|---|---|---|
| RM = DM | 100 % | 100 % | 0 % | 100 % | 92 % |
| EDF | 90 % | 100 % | 0 % | 50 % | **71 %** |

- **RM/DM dégradent par priorité** : seule la tâche la moins prioritaire (T3) est sacrifiée, et T1 garde R = 5 ms.
- **EDF provoque un effet domino** : les travaux en retard gardent une échéance ancienne, donc prioritaire. Ils retardent les suivants, et les dépassements se propagent jusqu'à T1, la tâche la plus fréquente (`results/gantt_surcharge.png`).

### Effet de la charge (C × k, `results/charge.png`)
Jusqu'à U = 0,975, les trois politiques tiennent 100 % des échéances. Au-delà de U = 1 :
- **RM/DM restent à 88 %** (seule T3 échoue) ;
- **EDF s'effondre** : 61 % à U = 1,04, puis 24 % à 1,10 et 10 % à 1,30.

### Tâches du système (paramètres M3 de Mayssa)
T1 vols 5/100, T4 décision 20/100, T3 IA 50/200, T2 files 10/500. Les tâches sporadiques sont prises à leur intervalle minimal, égal à leur échéance. On obtient U = 0,52 ≤ 0,757, donc RM est garanti, avec R = 5 / 25 / 75 / 85 ms.

Le C de T3 retenu (50 ms) est le pire cas du scénario. L'inférence mesurée par Malek est bien plus courte : 3 ms au pire cas observé.

## M6 : ordonnancement guidé par l'IA

**Règle de priorité.** Le risque prédit définit trois classes :

| Risque | Classe |
|---|---|
| ≥ 0,80 | URGENT |
| 0,50 à 0,80 | ÉLEVÉ |
| < 0,50 | NORMAL |

À l'intérieur d'une classe, les vols sont servis dans l'ordre d'arrivée.

**Garantie.** T1 (vols) et T4 (décisions) restent **toujours au-dessus** des traitements de vols. L'IA ne réordonne que la classe non critique.

**Situation simulée.** Une rafale arrive dans l'ordre TU702, TU703, TU701, ce qui est le cas le plus défavorable pour TU701 en FIFO. Chaque vol enchaîne trois traitements : recherche de porte (8 ms), calcul de chemin (12 ms), notification (5 ms).

| Vol | Risque | Classe | FIXE porte/chemin/notif (ms) | IA porte/chemin/notif (ms) |
|---|---|---|---|---|
| TU702 | 0,20 | NORMAL | 33 / 45 / 50 | 83 / 95 / 100 |
| TU703 | 0,65 | ÉLEVÉ | 57 / 69 / 74 | 57 / 69 / 74 |
| TU701 | 0,87 | URGENT | 81 / 93 / **98** | 31 / 43 / **48** |

| Tâche critique | D | Rmax FIXE | Rmax IA | Dépassements |
|---|---|---|---|---|
| T1_vols | 100 | 5 | 5 | 0 |
| T4_decision | 100 | 25 | 25 | 0 |

- **Effet sur TU701** : sa notification arrive 50 ms plus tôt (98 → 48 ms).
- **Effet sur TU702** : il attend 50 ms de plus. C'est le compromis voulu, puisqu'il n'a aucune correspondance.
- **Tâches critiques** : leurs temps de réponse sont **identiques** dans les deux exécutions.
- **Avec 5 vols normaux en plus** (`./ai_sched 5`) : TU701 passe de 268 à 43 ms.

### Prédiction probabiliste et garantie déterministe
- **Le risque est une estimation statistique.** Le modèle peut se tromper (rappel 0,85, donc environ 15 % des correspondances manquées non détectées), et sa valeur change avec les entrées.
- **Il ne sert donc qu'à ordonner les traitements non critiques.** Une erreur de l'IA retarde un vol non critique, mais ne fait jamais manquer une échéance de T1 ou T4.
- **Les échéances critiques reposent sur une analyse déterministe** (bornes de pire cas, temps de réponse ci-dessus), qui ne dépend pas de l'IA.

### Remarque sur le modèle actuel (`ia/models/model.joblib`)
Le serveur de `ia/` renvoie actuellement **0,73** pour TU701 @ G18 et **0,47** pour TU703. Le README de `ia/` annonce 0,86 et 0,39, et `test_client.py` affiche « TU701 urgent : NON ».

Avec ces valeurs, TU701 passe en classe ÉLEVÉ, mais reste traité en premier : `./ai_sched 0 ai` donne toujours une notification à 48 ms au lieu de 98. Le modèle et le README de `ia/` sont à revoir avec Malek.
