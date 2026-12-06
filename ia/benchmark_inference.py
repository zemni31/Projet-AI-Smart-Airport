"""
benchmark_inference.py - Temps d'inférence de predict_risk() (indispensable pour la deadline de T3)

Mesure N appels successifs (modèle déjà chargé) : moyenne, médiane, p99 et pire cas.
Utilisation :  python benchmark_inference.py --n 1000
"""
import argparse
import json
import time

import numpy as np

from predict_risk import predict_risk, _load


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--n", type=int, default=1000)
    args = ap.parse_args()

    t0 = time.perf_counter()
    _load()
    load_ms = (time.perf_counter() - t0) * 1000

    rng = np.random.default_rng(0)
    for _ in range(20):                      # échauffement (caches, allocation)
        predict_risk(20, 35, 10, 450, 12)

    times = []
    for _ in range(args.n):
        x = (rng.uniform(0, 120), rng.integers(1, 81), rng.uniform(10, 180),
             rng.uniform(100, 1500), rng.uniform(0, 45))
        t = time.perf_counter()
        predict_risk(*x)
        times.append((time.perf_counter() - t) * 1000)

    times = np.array(times)
    res = {
        "n_appels": args.n,
        "chargement_modele_ms": round(load_ms, 2),
        "moyenne_ms": round(times.mean(), 3),
        "mediane_ms": round(float(np.median(times)), 3),
        "p99_ms": round(float(np.percentile(times, 99)), 3),
        "pire_cas_ms": round(times.max(), 3),
    }
    print(json.dumps(res, indent=2, ensure_ascii=False))
    with open("results/inference_time.json", "w") as f:
        json.dump(res, f, indent=2, ensure_ascii=False)

    print(f"\nRisque TU701 en G15 (retard 20, 35 corresp., 10 min, 450 m, 12 min) = "
          f"{predict_risk(20, 35, 10, 450, 12):.2f}")
    print("Deadline T3 = 200 ms -> marge :", round(200 - res["pire_cas_ms"], 1), "ms")


if __name__ == "__main__":
    main()
