"""
make_figures.py - Figures du chapitre IA du rapport (à lancer après train.py)

Produit dans figures/ :
  fig_confusion.png      matrice de confusion du modèle retenu (jeu de test)
  fig_risque_distance.png risque de TU701 selon la distance porte -> G20 (G15 et G18 marquées)
  fig_inference.png      distribution de 1000 temps d'inférence
Utilisation :  python make_figures.py
"""
import os
import time

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from sklearn.metrics import confusion_matrix
from sklearn.model_selection import train_test_split

from predict_risk import predict_risk, _load

FEATURES = ["delay", "nb_connections", "time_left", "gate_distance", "security_wait"]
BLUE, INK, MUTED, GRID = "#2a6fdb", "#1f2328", "#6b7280", "#e5e7eb"
os.makedirs("figures", exist_ok=True)
plt.rcParams.update({"font.size": 10, "axes.edgecolor": MUTED, "axes.labelcolor": INK,
                     "xtick.color": MUTED, "ytick.color": MUTED, "axes.spines.top": False,
                     "axes.spines.right": False})
model = _load()

# 1) Matrice de confusion (même découpage que train.py : graine 42, 20 %, stratifié)
df = pd.read_csv("data/dataset.csv").dropna()
df = df[(df["delay"] >= 0) & (df["gate_distance"] >= 0) & (df["security_wait"] >= 0)]
_, X_test, _, y_test = train_test_split(df[FEATURES], df["missed"], test_size=0.2,
                                        stratify=df["missed"], random_state=42)
cm = confusion_matrix(y_test, model.predict(X_test))
fig, ax = plt.subplots(figsize=(4.2, 3.6))
ax.imshow(cm, cmap="Blues")
labels = ["réussie", "manquée"]
for i in range(2):
    for j in range(2):
        ax.text(j, i, f"{cm[i, j]}", ha="center", va="center", fontsize=13,
                color="white" if cm[i, j] > cm.max() / 2 else INK)
ax.set_xticks([0, 1], labels)
ax.set_yticks([0, 1], labels)
ax.set_xlabel("Classe prédite")
ax.set_ylabel("Classe réelle")
for s in ax.spines.values():
    s.set_visible(False)
fig.savefig("figures/fig_confusion.png", dpi=200, bbox_inches="tight")
plt.close(fig)

# 2) Risque de TU701 selon la distance jusqu'à G20 (autres entrées fixées par le scénario)
d = np.linspace(0, 1000, 101)
r = [predict_risk(20, 35, 10, x, 12) for x in d]
fig, ax = plt.subplots(figsize=(6, 3.4))
ax.grid(axis="y", color=GRID, lw=0.8)
ax.axhline(0.80, color=MUTED, lw=1, ls="--")
ax.text(1000, 0.81, "seuil urgent 0,80", ha="right", va="bottom", color=MUTED, fontsize=9)
ax.plot(d, r, color=BLUE, lw=2)
for gate, dist in [("G18", 250), ("G15", 450)]:
    y = predict_risk(20, 35, 10, dist, 12)
    ax.plot(dist, y, "o", ms=7, color=BLUE, mec="white", mew=2)
    ax.annotate(f"{gate} : {y:.2f}".replace(".", ","), (dist, y), xytext=(0, -18),
                textcoords="offset points", ha="center", color=INK, fontsize=9)
ax.set_xlabel("Distance de la porte candidate à G20 (m)")
ax.set_ylabel("Risque de correspondance manquée")
ax.set_xlim(0, 1000)
ax.set_ylim(0.5, 1.0)
fig.savefig("figures/fig_risque_distance.png", dpi=200, bbox_inches="tight")
plt.close(fig)

# 3) Distribution des temps d'inférence
rng = np.random.default_rng(0)
for _ in range(20):
    predict_risk(20, 35, 10, 450, 12)
times = []
for _ in range(1000):
    x = (rng.uniform(0, 120), rng.integers(1, 81), rng.uniform(-20, 120),
         rng.uniform(0, 1000), rng.uniform(0, 45))
    t = time.perf_counter()
    predict_risk(*x)
    times.append((time.perf_counter() - t) * 1000)
times = np.array(times)
fig, ax = plt.subplots(figsize=(6, 3.2))
ax.grid(axis="y", color=GRID, lw=0.8)
ax.hist(times, bins=40, color=BLUE, edgecolor="white", linewidth=1)
ax.axvline(times.mean(), color=INK, lw=1)
ax.text(times.mean(), ax.get_ylim()[1] * 0.95, f"  moyenne {times.mean():.2f} ms".replace(".", ","),
        color=INK, fontsize=9, va="top")
p99 = np.percentile(times, 99)
ax.set_xlim(0, p99 * 1.6)
ax.text(p99 * 1.58, ax.get_ylim()[1] * 0.80,
        f"pire cas observé : {times.max():.2f} ms\n(hors cadre)".replace(".", ","),
        ha="right", va="top", color=MUTED, fontsize=9)
ax.set_xlabel("Temps d'inférence d'un appel à predict_risk() (ms)")
ax.set_ylabel("Nombre d'appels")
fig.savefig("figures/fig_inference.png", dpi=200, bbox_inches="tight")
plt.close(fig)
print(f"3 figures écrites dans figures/ (moyenne {times.mean():.3f} ms, pire cas {times.max():.3f} ms)")
