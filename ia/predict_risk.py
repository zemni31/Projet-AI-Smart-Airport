"""
predict_risk.py - Fonction partagée predict_risk() (contrat d'interface, section 3.2)

  predict_risk(delay, nb_connections, time_left, gate_distance, security_wait) -> risk (0 à 1)

En Python :      from predict_risk import predict_risk
En ligne de commande (pour le code C, via popen) :
                 python predict_risk.py 20 35 10 450 12      -> TU701 en G15
Mode factice :   python predict_risk.py --mock 20 35 10 450 12  -> affiche 0.8700
Unités (contrat de Rihab) : minutes, mètres ; time_left a déjà les 15 + 10 min retirées.
"""
import os
import sys
import warnings

import joblib
import pandas as pd

warnings.filterwarnings("ignore")
FEATURES = ["delay", "nb_connections", "time_left", "gate_distance", "security_wait"]
MODEL_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "models", "model.joblib")
MOCK_RISK = 0.87

_model = None  # chargé une seule fois (le chargement est lent, la prédiction est rapide)


def _load():
    global _model
    if _model is None:
        _model = joblib.load(MODEL_PATH)
    return _model


def predict_risk(delay, nb_connections, time_left, gate_distance, security_wait):
    """Retourne la probabilité (0..1) que la correspondance soit manquée."""
    x = pd.DataFrame([[delay, nb_connections, time_left, gate_distance, security_wait]],
                     columns=FEATURES)
    return float(_load().predict_proba(x)[0, 1])


def predict_risk_mock(*_args):
    """Version factice livrée le jour 1 pour débloquer les autres modules."""
    return MOCK_RISK


if __name__ == "__main__":
    args = sys.argv[1:]
    mock = "--mock" in args
    args = [a for a in args if a != "--mock"]
    if len(args) != 5:
        print("Usage: python predict_risk.py [--mock] delay nb_connections time_left gate_distance security_wait",
              file=sys.stderr)
        sys.exit(1)
    vals = [float(a) for a in args]
    risk = predict_risk_mock(*vals) if mock else predict_risk(*vals)
    print(f"{risk:.4f}")
