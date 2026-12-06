"""
test_client.py - Joue le rôle du nœud C : envoie les RISK_REQUEST du scénario de référence
Utilisation (serveur lancé avant) :  python test_client.py --port 5001

Valeurs tirées de docs/AI_Smart_Airport_Scenario.pdf :
  TU701 : retard 20, 35 corresp., time_left = 35-15-10 = 10 min, sécurité 12 min
          G15 -> G20 = 450 m ; G18 -> G20 = 250 m
  TU703 : retard 5, 30 corresp., time_left = 50-15-10 = 25 min, G20 -> G15 = 450 m
"""
import argparse
import json
import socket
import time

REQUESTS = [
    {"flight": "TU701", "gate": "G15", "delay": 20, "nb_connections": 35, "time_left": 10, "gate_distance": 450, "security_wait": 12},
    {"flight": "TU701", "gate": "G18", "delay": 20, "nb_connections": 35, "time_left": 10, "gate_distance": 250, "security_wait": 12},
    {"flight": "TU703", "gate": "G20", "delay": 5, "nb_connections": 30, "time_left": 25, "gate_distance": 450, "security_wait": 12},
]

ap = argparse.ArgumentParser()
ap.add_argument("--port", type=int, default=5001)
args = ap.parse_args()

results = {}
with socket.create_connection(("127.0.0.1", args.port)) as s, s.makefile("r") as rf:
    for i, p in enumerate(REQUESTS, start=1):
        msg = {"id": 1000 + i, "type": "RISK_REQUEST", "origin": "NODE_C",
               "timestamp": int(time.time() * 1000), "payload": p}
        t = time.perf_counter()
        s.sendall((json.dumps(msg) + "\n").encode())
        resp = json.loads(rf.readline())
        rtt = (time.perf_counter() - t) * 1000
        r = resp["payload"]
        results[(r["flight"], r["gate"])] = r["risk"]
        print(f"{r['flight']} @ {r['gate']} : risque = {r['risk']:.2f}  "
              f"(inférence {r['inference_ms']} ms, aller-retour {rtt:.2f} ms)")

# Vérification des décisions du scénario
g15, g18, tu703 = results[("TU701", "G15")], results[("TU701", "G18")], results[("TU703", "G20")]
print("\nVérifications du scénario :")
print(f"  TU701 urgent (risque >= 0.80)        : {'OK' if max(g15, g18) >= 0.80 else 'NON'}")
print(f"  TU701 choisit G18 (risque minimal)   : {'OK' if g18 < g15 else 'NON'}")
print(f"  TU703 normal (risque < 0.80)         : {'OK' if tu703 < 0.80 else 'NON'}")
