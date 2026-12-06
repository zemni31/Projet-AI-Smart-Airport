"""
generate_data.py - Générateur de données synthétiques (Milestone 2, Malek)

Respecte le contrat de Rihab (docs/AI_Smart_Airport_Architecture.pdf et Scenario.pdf).
Chaque ligne = un groupe de passagers en correspondance, évalué pour une porte candidate.

Variables d'entrée (mêmes noms et unités que le payload RISK_REQUEST) :
  delay           : retard annoncé par le vol (min)                       0..120
  nb_connections  : passagers en correspondance                           1..80
  time_left       : marge = départ suivant - arrivée estimée - 15 - 10 (min)
                    (débarquement 15 min et bagages 10 min déjà retirés)  -20..120
  gate_distance   : distance de la porte candidate à la porte de départ (m) 0..1000
  security_wait   : attente annoncée au contrôle de sécurité (min)        0..45
Sortie : missed = 1 si la correspondance est manquée, 0 sinon.

Utilisation :  python generate_data.py --n 10000 --seed 42 --out data/dataset.csv
"""
import argparse
import os
import numpy as np
import pandas as pd


def generate(n: int, seed: int) -> pd.DataFrame:
    rng = np.random.default_rng(seed)  # graine fixée => résultats reproductibles

    # 1) Variables d'entrée : ce que le système connaît au moment de la décision
    delay = np.clip(rng.exponential(18, n), 0, 120)           # surtout de petits retards
    nb_connections = rng.integers(1, 81, n)
    time_left = rng.uniform(-20, 120, n)
    gate_distance = rng.uniform(0, 1000, n)
    security_wait = np.clip(rng.gamma(2.0, 6.0, n), 0, 45)    # moyenne ~12 min

    # 2) Ce que le système ne connaît PAS (aléas réels) -> c'est ce qui rend la prédiction utile
    walk_speed = rng.normal(80, 15, n).clip(40, 130)           # 80 m/min en moyenne (contrat)
    walk = gate_distance / walk_speed
    security_real = security_wait * rng.lognormal(0, 0.4, n)   # l'attente réelle s'écarte de l'annonce
    drift = delay * rng.uniform(0, 0.10, n)                    # un vol en retard dérive encore un peu
    group = 0.05 * nb_connections                              # un grand groupe avance plus lentement
    boarding_close = 2                                         # fermeture de la porte avant le départ
    other = rng.normal(0, 12, n)                               # tout le reste (attente du vol, file prioritaire...)

    # 3) Marge réelle : négative => le groupe arrive trop tard
    margin = time_left - (walk + security_real + drift + group + boarding_close) + other
    missed = (margin < 0).astype(int)

    # 4) Bruit d'étiquetage : 2 % d'erreurs de saisie
    flip = rng.uniform(0, 1, n) < 0.02
    missed[flip] = 1 - missed[flip]

    df = pd.DataFrame({
        "delay": delay.round(1),
        "nb_connections": nb_connections,
        "time_left": time_left.round(1),
        "gate_distance": gate_distance.round(0),
        "security_wait": security_wait.round(1),
        "missed": missed,
    })

    # 5) 1 % de valeurs manquantes dans deux colonnes, pour l'étape de nettoyage
    for col in ["security_wait", "gate_distance"]:
        idx = rng.choice(n, size=n // 100, replace=False)
        df.loc[idx, col] = np.nan
    return df


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--n", type=int, default=10000)
    ap.add_argument("--seed", type=int, default=42)
    ap.add_argument("--out", default="data/dataset.csv")
    args = ap.parse_args()

    os.makedirs(os.path.dirname(args.out) or ".", exist_ok=True)
    df = generate(args.n, args.seed)
    df.to_csv(args.out, index=False)
    print(f"{len(df)} lignes écrites dans {args.out}")
    print(f"Taux de correspondances manquées : {df['missed'].mean():.1%}")
    print(df.describe().round(2).to_string())
