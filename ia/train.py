"""
train.py - Préparation, entraînement, évaluation et export du modèle (Milestone 2, Malek)

Étapes :
 1. chargement + nettoyage (suppression des lignes incomplètes, valeurs aberrantes)
 2. découpage train/test 80/20 stratifié
 3. normalisation (StandardScaler) intégrée dans un Pipeline
 4. entraînement de 3 modèles : régression logistique, Random Forest, petit MLP
 5. métriques : accuracy, précision, rappel, F1, AUC, matrice de confusion
 6. choix du meilleur (F1) et export -> models/model.joblib

Utilisation :  python train.py --data data/dataset.csv
"""
import argparse
import json
import os
import time

import joblib
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import pandas as pd
from sklearn.ensemble import RandomForestClassifier
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import (accuracy_score, confusion_matrix, f1_score,
                             precision_score, recall_score, roc_auc_score,
                             ConfusionMatrixDisplay)
from sklearn.model_selection import train_test_split
from sklearn.neural_network import MLPClassifier
from sklearn.pipeline import Pipeline
from sklearn.preprocessing import StandardScaler

FEATURES = ["delay", "nb_connections", "time_left", "gate_distance", "security_wait"]
TARGET = "missed"
SEED = 42


def load_and_clean(path):
    df = pd.read_csv(path)
    n0 = len(df)
    df = df.dropna()                                     # lignes incomplètes
    # valeurs impossibles (time_left peut être négatif : marge déjà dépassée)
    df = df[(df["delay"] >= 0) & (df["gate_distance"] >= 0) & (df["security_wait"] >= 0)]
    print(f"Nettoyage : {n0} -> {len(df)} lignes ({n0 - len(df)} supprimées)")
    return df


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="data/dataset.csv")
    ap.add_argument("--outdir", default="models")
    args = ap.parse_args()
    os.makedirs(args.outdir, exist_ok=True)
    os.makedirs("results", exist_ok=True)

    df = load_and_clean(args.data)
    X, y = df[FEATURES], df[TARGET]
    X_train, X_test, y_train, y_test = train_test_split(
        X, y, test_size=0.2, stratify=y, random_state=SEED)

    # Le scaler est dans le pipeline : il n'apprend que sur le train (pas de fuite de données)
    candidates = {
        "LogisticRegression": LogisticRegression(max_iter=1000),
        "RandomForest": RandomForestClassifier(n_estimators=100, max_depth=10, random_state=SEED),
        "MLP": MLPClassifier(hidden_layer_sizes=(16, 8), max_iter=500, random_state=SEED),
    }

    results, fitted = [], {}
    for name, clf in candidates.items():
        pipe = Pipeline([("scaler", StandardScaler()), ("clf", clf)])
        t0 = time.perf_counter()
        pipe.fit(X_train, y_train)
        train_s = time.perf_counter() - t0
        y_pred = pipe.predict(X_test)
        y_proba = pipe.predict_proba(X_test)[:, 1]
        # temps d'une prédiction unitaire (comme en production : 1 vol à la fois)
        one = X_test.iloc[[0]]
        for _ in range(10):
            pipe.predict_proba(one)
        t1 = time.perf_counter()
        for _ in range(200):
            pipe.predict_proba(one)
        infer_ms = (time.perf_counter() - t1) / 200 * 1000
        r = {
            "model": name,
            "accuracy": accuracy_score(y_test, y_pred),
            "precision": precision_score(y_test, y_pred),
            "recall": recall_score(y_test, y_pred),
            "f1": f1_score(y_test, y_pred),
            "auc": roc_auc_score(y_test, y_proba),
            "train_time_s": train_s,
            "inference_ms": infer_ms,
        }
        results.append(r)
        fitted[name] = pipe

        cm = confusion_matrix(y_test, y_pred)
        ConfusionMatrixDisplay(cm, display_labels=["réussie", "manquée"]).plot(cmap="Blues")
        plt.title(f"Matrice de confusion - {name}")
        plt.savefig(f"results/confusion_{name}.png", dpi=150, bbox_inches="tight")
        plt.close()

    table = pd.DataFrame(results).set_index("model").round(3)
    print("\n=== Performances sur le jeu de test ===")
    print(table)
    table.to_csv("results/performances.csv")

    # Choix : parmi les modèles à moins de 0,01 du meilleur F1 (écart non significatif),
    # on garde le plus simple. Ordre de préférence : régression logistique, MLP, Random Forest.
    # La régression logistique est monotone : une porte plus éloignée ne peut jamais donner
    # un risque plus faible, ce qui rend la comparaison des portes candidates fiable.
    close = table[table["f1"] >= table["f1"].max() - 0.01]
    best = next(m for m in ["LogisticRegression", "MLP", "RandomForest"] if m in close.index)
    print(f"\nModèles équivalents en F1 : {list(close.index)}")
    print(f"Modèle retenu (le plus simple parmi eux) : {best}")
    joblib.dump(fitted[best], os.path.join(args.outdir, "model.joblib"))
    with open(os.path.join(args.outdir, "model_info.json"), "w") as f:
        json.dump({"best_model": best, "features": FEATURES,
                   "metrics": table.loc[best].to_dict()}, f, indent=2)
    print(f"Modèle exporté dans {args.outdir}/model.joblib")


if __name__ == "__main__":
    main()
