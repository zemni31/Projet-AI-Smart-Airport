#ifndef IA_MOCK_H
#define IA_MOCK_H

/* Version factice de predict_risk() (contrat de Malek).
 * Meme signature : retourne un risque entre 0 et 1.
 * A remplacer par l'appel reel a l'integration. */
double predict_risk(double delay, double nb_connections, double time_left,
                    double gate_distance, double security_wait);

#endif