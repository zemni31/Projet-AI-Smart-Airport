"""Trace la latence TCP en fonction du debit a partir de latency.csv.
Usage : python3 plot_latency.py
"""
import csv
import matplotlib.pyplot as plt

with open("latency.csv", newline="") as f:
    rows = [r for r in csv.DictReader(f) if r["pad"] == "0"]

rates = [int(r["rate"]) for r in rows]
avg = [float(r["avg_ms"]) for r in rows]
p95 = [float(r["p95_ms"]) for r in rows]
mx = [float(r["max_ms"]) for r in rows]

plt.figure(figsize=(6, 4))
plt.plot(rates, avg, "o-", label="RTT moyen")
plt.plot(rates, p95, "s-", label="RTT p95")
plt.plot(rates, mx, "^-", label="RTT max")
plt.xscale("log")
plt.xlabel("Debit (messages/s)")
plt.ylabel("RTT message -> ACK (ms)")
plt.title("Latence TCP en fonction du debit")
plt.grid(True, which="both", alpha=0.3)
plt.legend()
plt.tight_layout()
plt.savefig("latency.png", dpi=150)
print("latency.png genere")