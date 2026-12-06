# Chapitre – Données et modèle d'intelligence artificielle (Malek)

## 1. Question posée au modèle
Le modèle répond à une question précise du système : **« pour ce groupe de passagers en correspondance, et pour cette porte candidate, quelle est la probabilité que la correspondance soit manquée ? »**
C'est une classification binaire (0 = réussie, 1 = manquée). On utilise la probabilité de la classe 1 comme **score de risque entre 0 et 1**. Le nœud C (Decision) l'appelle pour chaque porte candidate et retient la porte au risque minimal. Un vol est déclaré urgent si son risque est ≥ 0,80.

## 2. Données d'entrée
Les entrées sont exactement celles du message `RISK_REQUEST` défini dans le contrat d'interface :

| Variable | Signification | Unité | Loi de tirage dans le générateur |
|---|---|---|---|
| delay | retard annoncé par le vol | min | exponentielle (moyenne 18), bornée à 120 |
| nb_connections | passagers en correspondance | — | uniforme 1–80 |
| time_left | départ suivant − arrivée estimée − 15 min (débarquement) − 10 min (bagages) | min | uniforme −20 à 120 |
| gate_distance | distance porte candidate → porte de départ | m | uniforme 0–1000 |
| security_wait | attente annoncée à la sécurité | min | gamma (moyenne ≈ 12), bornée à 45 |

`time_left` peut être négatif : la marge est alors déjà dépassée avant même la marche et la sécurité.

### Générateur de données
Aucune donnée réelle n'étant disponible, `generate_data.py` produit 10 000 situations simulées. L'étiquette n'est pas tirée au hasard : elle découle d'un modèle physique. Le système connaît les cinq entrées, mais la réalité contient des aléas qu'il ne connaît pas :
- vitesse de marche réelle : 80 m/min en moyenne (valeur du contrat), écart-type 15 ;
- attente réelle à la sécurité : l'attente annoncée multipliée par un facteur log-normal (l'annonce n'est qu'une estimation) ;
- dérive du retard : jusqu'à 10 % du retard annoncé en plus ;
- lenteur du groupe : 0,05 min par passager ;
- fermeture de la porte : 2 min avant le départ ;
- autres aléas (vol retenu pour un groupe, file prioritaire…) : bruit gaussien d'écart-type 12 min.

La **marge réelle** vaut
marge = time_left − (marche + sécurité réelle + dérive + groupe + 2) + aléa.
La correspondance est manquée si marge < 0. Ensuite, 2 % des étiquettes sont inversées (erreurs de saisie) et 1 % des valeurs de deux colonnes sont effacées, pour justifier l'étape de nettoyage. On obtient 32 % de correspondances manquées. La graine est fixée (42) : les résultats sont reproductibles.

Les paramètres de ces aléas ont été réglés pour que le scénario de référence donne les mêmes décisions que le document de scénario (section 6).

## 3. Préparation
- **Nettoyage** : suppression des 198 lignes incomplètes ou impossibles (9 802 lignes restantes). Les valeurs négatives de `time_left` sont conservées, car elles sont valides.
- **Découpage** : 80 % entraînement, 20 % test, stratifié (même proportion de correspondances manquées dans les deux).
- **Normalisation** : StandardScaler placé dans un pipeline. Il calcule moyenne et écart-type sur le seul jeu d'entraînement, ce qui évite toute fuite d'information du test vers l'entraînement.

## 4. Modèles et performances
Trois modèles ont été entraînés et évalués sur le même jeu de test (1 961 lignes) :

| Modèle | Accuracy | Précision | Rappel | F1 | AUC | Inférence (ms) |
|---|---|---|---|---|---|---|
| Régression logistique | 0,911 | 0,868 | 0,853 | 0,860 | 0,953 | 0,62 |
| Random Forest (100 arbres) | 0,910 | 0,885 | 0,828 | 0,855 | 0,948 | 3,92 |
| Réseau de neurones (16-8) | 0,911 | 0,885 | 0,831 | 0,857 | 0,950 | 0,48 |

- **Précision** : parmi les correspondances annoncées « manquées », environ 88 % le sont réellement.
- **Rappel** : parmi les correspondances réellement manquées, le modèle en détecte environ 83 %.
- **F1** : moyenne harmonique de la précision et du rappel.
- **AUC** : capacité à classer un cas manqué au-dessus d'un cas réussi (1 = parfait, 0,5 = hasard).

Les matrices de confusion sont dans `results/confusion_*.png`.

Les trois modèles sont à moins de 0,01 de F1 les uns des autres : l'écart n'est pas significatif. Le plafond vient des aléas inconnus du système, pas des modèles. **Règle de choix** : parmi les modèles équivalents en F1, on garde le plus rapide, car le temps d'inférence entre dans la deadline de T3. Le modèle retenu est le **réseau de neurones (MLP)**.

## 5. Temps d'inférence
Mesure sur 1 000 appels successifs (`benchmark_inference.py`), modèle déjà chargé en mémoire :

| Mesure | Valeur |
|---|---|
| Chargement du modèle (une seule fois) | ≈ 470 ms |
| Moyenne | 0,79 ms |
| Médiane | 0,78 ms |
| 99e centile | 0,91 ms |
| Pire cas observé | 0,95 ms |

Le document d'architecture estimait l'inférence à 10–50 ms. La valeur mesurée est bien plus faible, ce qui laisse à T3 (deadline 200 ms) une marge de plus de 199 ms. Deux conséquences pour l'architecture :
1. Le modèle est **chargé au démarrage du nœud B**, jamais à chaque requête : un chargement (≈ 470 ms) dépasserait à lui seul la deadline de T3. C'est pourquoi le nœud B est un serveur persistant (`risk_server.py`).
2. Le premier appel après chargement est plus lent ; le serveur fait une prédiction d'échauffement au démarrage.

Le pire cas observé est une mesure, pas une garantie. Sous Linux standard (non temps réel), un pic plus long reste possible ; la deadline de T3 garde donc une marge.

## 6. Sortie du modèle et rôle dans la décision
Résultats sur le scénario de référence (messages `RISK_REQUEST` envoyés par le nœud C) :

| Vol @ porte | delay | nb | time_left | distance | sécurité | Risque | Valeur du scénario |
|---|---|---|---|---|---|---|---|
| TU701 @ G15 | 20 | 35 | 10 | 450 m | 12 | **0,88** | 0,87 |
| TU701 @ G18 | 20 | 35 | 10 | 250 m | 12 | **0,86** | 0,62 |
| TU703 @ G20 | 5 | 30 | 25 | 450 m | 12 | **0,39** | 0,41 |

Les trois décisions du scénario sont retrouvées :
1. TU701 est **urgent** (risque ≥ 0,80).
2. Le risque en G18 est inférieur à celui en G15 (porte plus proche de G20) : **TU701 reçoit G18**, et TU702 est déplacé vers G15.
3. TU703 est un **vol normal** (0,39 < 0,80) et garde G20.

Le risque de TU701 en G18 (0,86) est plus élevé que la valeur fixée à la main dans le document (0,62). C'est cohérent : avec une marge de 10 min, 12 min de sécurité et 3,1 min de marche, la marge déterministe est déjà de −5 min. Le modèle juge donc la correspondance très compromise quelle que soit la porte ; il indique seulement que G18 est la moins mauvaise.

L'IA **influence réellement la décision** : c'est elle qui fixe le statut urgent et le choix de la porte. Elle reste une **prédiction probabiliste** : 0,88 n'est pas une certitude. Elle ne fait que classer des options et réordonner des tâches non critiques ; les deadlines des tâches critiques restent garanties par l'ordonnancement déterministe.

## 7. Limites
- **Données simulées** : le modèle apprend les règles du générateur, pas la réalité d'un aéroport. Avec des données réelles, il faudrait remesurer les performances.
- **Hors domaine** : le modèle n'a jamais vu de situations hors des plages d'entraînement (retard > 120 min, distance > 1 000 m).
- **Une seule machine** : le temps d'inférence a été mesuré sur une seule machine.
- **Calibration** : les probabilités sont réglées pour un scénario donné. Le seuil de 0,80 dépend de cette calibration.
