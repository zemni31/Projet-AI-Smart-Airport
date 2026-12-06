git checkout -b ferdawes-sched"""Figures du module ordonnancement (M5, M6) à partir des CSV écrits par
sched_sim et ai_sched (option --csv).

    python3 plot_sched.py results        # lit results/*.csv, écrit results/*.png
"""
import csv
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

# Palette catégorielle, ordre fixe (une couleur par tâche, jamais réattribuée)
SERIES = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2"]
TEXT, MUTED, GRID = "#1f1f1f", "#6b6b6b", "#e4e4e4"

plt.rcParams.update({
    "font.size": 10, "axes.edgecolor": MUTED, "axes.labelcolor": TEXT,
    "xtick.color": MUTED, "ytick.color": MUTED, "axes.spines.top": False,
    "axes.spines.right": False, "figure.dpi": 150,
})


def read(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def segments(times):
    """[t0, t1, …] -> [(début, durée), …] en regroupant les ticks consécutifs."""
    out = []
    for t in sorted(times):
        if out and out[-1][0] + out[-1][1] == t:
            out[-1] = (out[-1][0], out[-1][1] + 1)
        else:
            out.append((t, 1))
    return out


def gantt(d, scen):
    tasks = read(f"{d}/tasks_{scen}.csv")
    trace = read(f"{d}/trace_{scen}.csv")
    misses = read(f"{d}/misses_{scen}.csv")
    names = [t["task"] for t in tasks]
    color = {n: SERIES[i] for i, n in enumerate(names)}
    H = max(int(r["t"]) for r in trace) + 1
    pols = ["RM", "DM", "EDF"]
    fig, axes = plt.subplots(len(pols), 1, figsize=(10, 1.0 + 1.15 * len(pols) * len(names) / 3), sharex=True)
    for ax, pol in zip(axes, pols):
        for row, n in enumerate(names):
            y = len(names) - 1 - row
            ts = [int(r["t"]) for r in trace if r["policy"] == pol and r["task"] == n]
            ax.broken_barh(segments(ts), (y - 0.32, 0.64), facecolors=color[n],
                           edgecolors="white", linewidth=1)
            task = tasks[row]
            P, O = int(task["P"]), int(task["O"])
            for r in range(O, H, P):            # réveils
                ax.plot([r, r], [y - 0.42, y + 0.42], color=MUTED, lw=0.8)
            for m in misses:                   # échéances dépassées
                if m["policy"] == pol and m["task"] == n:
                    ax.plot(int(m["t"]), y + 0.5, marker="v", color=TEXT, ms=7)
        ax.set_yticks(range(len(names)))
        ax.set_yticklabels(names[::-1])
        ax.set_ylim(-0.7, len(names) - 0.3)
        ax.set_title(pol, loc="left", fontsize=10, color=TEXT, fontweight="bold")
        ax.grid(axis="x", color=GRID, lw=0.6)
        ax.set_axisbelow(True)
    axes[-1].set_xlim(0, H + 2)
    axes[-1].set_xlabel("temps (ms)   —   trait gris : réveil,   ▼ : échéance dépassée")
    fig.tight_layout()
    out = f"{d}/gantt_{scen}.png"
    fig.savefig(out)
    plt.close(fig)
    print("écrit", out)


def charge(d):
    rows = read(f"{d}/charge.csv")
    fig, ax = plt.subplots(figsize=(7, 4))
    for i, pol in enumerate(["RM", "EDF"]):    # DM confondu avec RM ici (D = P)
        pts = [(float(r["U"]), float(r["global"])) for r in rows if r["policy"] == pol]
        xs, ys = zip(*pts)
        ax.plot(xs, ys, color=SERIES[i], lw=2, marker="o", ms=5)
        ax.annotate("RM = DM" if pol == "RM" else "EDF", (xs[-1], ys[-1]),
                    xytext=(6, 0), textcoords="offset points", va="center", color=TEXT)
    ax.axvline(1.0, color=MUTED, lw=1, ls="--")
    ax.text(1.005, 50, "U = 1", color=MUTED, rotation=90, va="center")
    ax.set_xlabel("facteur d'utilisation U")
    ax.set_ylabel("échéances respectées (%)")
    ax.set_ylim(0, 105)
    ax.grid(color=GRID, lw=0.6)
    ax.set_title("Effet de la charge (exemple de base, C × k)", loc="left", color=TEXT)
    fig.tight_layout()
    out = f"{d}/charge.png"
    fig.savefig(out)
    plt.close(fig)
    print("écrit", out)


def ai(d):
    rows = read(f"{d}/ai_sched.csv")
    flights = []
    for r in rows:
        if r["flight"] not in flights:
            flights.append(r["flight"])
    val = {(r["flight"], r["mode"]): int(r["notif"]) for r in rows}
    cls = {r["flight"]: (r["class"], float(r["risk"])) for r in rows}
    fig, ax = plt.subplots(figsize=(7, 3.8))
    w = 0.36
    for i, mode in enumerate(["FIXE", "IA"]):
        xs = [k + (i - 0.5) * (w + 0.03) for k in range(len(flights))]
        ys = [val[(f, mode)] for f in flights]
        bars = ax.bar(xs, ys, width=w, color=SERIES[i], label="priorités fixes (FIFO)" if mode == "FIXE" else "priorités guidées par l'IA")
        for b, y in zip(bars, ys):
            ax.text(b.get_x() + b.get_width() / 2, y + 1.5, f"{y}", ha="center", color=TEXT, fontsize=9)
    ax.set_xticks(range(len(flights)))
    ax.set_xticklabels([f"{f}\n{cls[f][0]} ({cls[f][1]:.2f})" for f in flights])
    ax.set_ylabel("fin de la notification (ms après l'arrivée)")
    ax.legend(frameon=False, loc="lower left", bbox_to_anchor=(0, 1.0), ncol=2)
    ax.set_ylim(0, max(val.values()) * 1.12)
    ax.grid(axis="y", color=GRID, lw=0.6)
    ax.set_axisbelow(True)
    fig.tight_layout()
    out = f"{d}/ai_notification.png"
    fig.savefig(out)
    plt.close(fig)
    print("écrit", out)


if __name__ == "__main__":
    d = sys.argv[1] if len(sys.argv) > 1 else "results"
    for scen in ["base", "dm", "surcharge"]:
        if os.path.exists(f"{d}/trace_{scen}.csv"):
            gantt(d, scen)
    if os.path.exists(f"{d}/charge.csv"):
        charge(d)
    if os.path.exists(f"{d}/ai_sched.csv"):
        ai(d)
