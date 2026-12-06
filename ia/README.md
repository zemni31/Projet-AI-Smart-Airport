# Module IA – nœud B, AI Predictor (Milestone 2, Malek)

Prédit le **risque de correspondance manquée** (0 à 1) pour une porte candidate.
Conforme à `docs/AI_Smart_Airport_Architecture.pdf` (sections 3, 4, 5) et `docs/AI_Smart_Airport_Scenario.pdf`.

## Installation
```bash
cd ia
python3 -m venv .venv && source .venv/bin/activate   # Windows : .venv\Scripts\activate
pip install -r requirements.txt
```

## Commandes (dans l'ordre)
| Étape | Commande | Produit |
|---|---|---|
| 1. Générer les données | `python generate_data.py --n 10000 --seed 42` | `data/dataset.csv` |
| 2. Entraîner + évaluer | `python train.py` | `models/model.joblib`, `results/performances.csv`, `results/confusion_*.png` |
| 3. Temps d'inférence | `python benchmark_inference.py --n 1000` | `results/inference_time.json` |
| 3b. Figures du rapport | `python make_figures.py` | `figures/*.png` |
| 4. Une prédiction | `python predict_risk.py 20 35 10 450 12` | risque de TU701 en G15 |
| 4b. Version factice | `python predict_risk.py --mock 20 35 10 450 12` | `0.8700` |
| 5. Nœud B | `python risk_server.py --port 5001` (ou `--mock`) | serveur TCP |
| 6. Test du nœud B | `python test_client.py --port 5001` | risques du scénario + vérifications |

## Interface
`predict_risk(delay, nb_connections, time_left, gate_distance, security_wait) -> risk`

| Entrée | Unité | Plage apprise | Définition (contrat) |
|---|---|---|---|
| delay | min | 0–120 | retard annoncé par le vol |
| nb_connections | passagers | 1–80 | passagers en correspondance |
| time_left | min | −20–120 | départ suivant − arrivée estimée − 15 (débarquement) − 10 (bagages) |
| gate_distance | m | 0–1000 | porte candidate → porte de départ du vol suivant |
| security_wait | min | 0–45 | attente annoncée à la sécurité |

**Python** : `from predict_risk import predict_risk`

**Socket (nœud C → nœud B)** : un message JSON par ligne.
```
-> {"id":1042,"type":"RISK_REQUEST","origin":"NODE_C","timestamp":1764054300123,
    "payload":{"flight":"TU701","gate":"G15","delay":20,"nb_connections":35,"time_left":10,"gate_distance":450,"security_wait":12}}
<- {"id":1042,"type":"RISK_RESULT","origin":"NODE_B","timestamp":...,
    "payload":{"flight":"TU701","gate":"G15","risk":0.82,"inference_ms":0.9}}
```
Le champ `inference_ms` est en plus du contrat (utile pour les mesures de T3) ; il peut être ignoré.

**Depuis C sans socket** (tests seulement) :
```c
FILE *p = popen("python3 ia/predict_risk.py 20 35 10 450 12", "r");
double risk; fscanf(p, "%lf", &risk); pclose(p);
```
⚠ `popen` recharge le modèle à chaque appel (~0,5 s) : incompatible avec la deadline de 200 ms de T3. En exécution réelle, utiliser le serveur.

## Résultats sur le scénario de référence
Modèle retenu : régression logistique (F1 = 0,892, AUC = 0,961, inférence ≈ 1 ms).

| Vol @ porte | Entrées | Risque modèle | Valeur du document | Décision |
|---|---|---|---|---|
| TU701 @ G15 | 20, 35, 10, 450, 12 | 0,82 | 0,87 | vol urgent (≥ 0,80) |
| TU701 @ G18 | 20, 35, 10, 250, 12 | 0,78 | 0,62 | **retenue** (risque minimal) |
| TU703 @ G20 | 5, 30, 25, 450, 12 | 0,50 | 0,41 | vol normal (< 0,80) |

Les trois décisions du scénario sont identiques ; seules les valeurs exactes diffèrent de celles fixées à la main avant l'entraînement.
