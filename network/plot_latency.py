"""Trace le temps de communication moyen en fonction du debit (latency.csv)."""
import csv
import matplotlib.pyplot as plt

with open("latency.csv", newline="") as f:
    rows = [r for r in csv.DictReader(f) if r["pad"] == "0"]

rates = [r["rate"] for r in rows]
rtt = [float(r["avg_ms"]) for r in rows]
one_way = [v / 2 for v in rtt]

x = range(len(rates))
w = 0.38
fig, ax = plt.subplots(figsize=(6, 4))
b1 = ax.bar([i - w / 2 for i in x], rtt, w, color="#5B2A86",
            label="Aller-retour moyen")
b2 = ax.bar([i + w / 2 for i in x], one_way, w, color="#B08CE0",
            label="Aller simple (estimé)")
ax.bar_label(b1, fmt="%.2f", padding=2)
ax.bar_label(b2, fmt="%.2f", padding=2)
ax.set_xticks(list(x))
ax.set_xticklabels(rates)
ax.set_xlabel("Débit (messages/s)")
ax.set_ylabel("Temps (ms)")
ax.set_title("Temps de communication TCP selon le débit")
ax.set_ylim(0, max(rtt) * 1.3)
ax.grid(axis="y", alpha=0.25)
ax.set_axisbelow(True)
ax.legend()
plt.tight_layout()
plt.savefig("latency.png", dpi=150)
print("latency.png genere")