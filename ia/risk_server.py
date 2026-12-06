"""
risk_server.py - Nœud B (AI Predictor) : serveur TCP local qui répond aux RISK_REQUEST

Le modèle est chargé UNE fois au démarrage -> chaque requête ne coûte que l'inférence.
Protocole : un message JSON par ligne, format de la section 4 du document d'architecture.

Requête (envoyée par le nœud C) :
 {"id":1042,"type":"RISK_REQUEST","origin":"NODE_C","timestamp":1764054300123,
  "payload":{"flight":"TU701","gate":"G15","delay":20,"nb_connections":35,
             "time_left":10,"gate_distance":450,"security_wait":12}}
Réponse :
 {"id":1042,"type":"RISK_RESULT","origin":"NODE_B","timestamp":...,
  "payload":{"flight":"TU701","gate":"G15","risk":0.85,"inference_ms":0.9}}

Utilisation :  python risk_server.py --port 5001        (ou --mock pour un risque fixe de 0.87)
"""
import argparse
import json
import socket
import threading
import time

from predict_risk import predict_risk, predict_risk_mock, _load

KEYS = ["delay", "nb_connections", "time_left", "gate_distance", "security_wait"]


def now_ms():
    return int(time.time() * 1000)


def handle(conn, mock):
    with conn, conn.makefile("r") as rf:
        for line in rf:
            msg = {}
            try:
                msg = json.loads(line)
                if msg.get("type") != "RISK_REQUEST":
                    raise ValueError(f"type attendu RISK_REQUEST, reçu {msg.get('type')}")
                p = msg["payload"]
                args = [float(p[k]) for k in KEYS]
                t = time.perf_counter()
                risk = predict_risk_mock(*args) if mock else predict_risk(*args)
                inf_ms = (time.perf_counter() - t) * 1000
                resp = {"id": msg.get("id"), "type": "RISK_RESULT", "origin": "NODE_B",
                        "timestamp": now_ms(),
                        "payload": {"flight": p.get("flight"), "gate": p.get("gate"),
                                    "risk": round(risk, 4), "inference_ms": round(inf_ms, 3)}}
            except Exception as e:  # message mal formé : on répond une erreur sans planter le serveur
                resp = {"id": msg.get("id") if isinstance(msg, dict) else None, "type": "ERROR",
                        "origin": "NODE_B", "timestamp": now_ms(), "payload": {"error": str(e)}}
            conn.sendall((json.dumps(resp) + "\n").encode())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=5001)
    ap.add_argument("--mock", action="store_true")
    args = ap.parse_args()
    if not args.mock:
        _load()
        predict_risk(20, 35, 10, 450, 12)   # échauffement : le 1er appel est plus lent
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind((args.host, args.port))
        s.listen()
        print(f"Nœud B {'(MOCK) ' if args.mock else ''}en écoute sur {args.host}:{args.port}", flush=True)
        while True:
            conn, _ = s.accept()
            threading.Thread(target=handle, args=(conn, args.mock), daemon=True).start()


if __name__ == "__main__":
    main()
