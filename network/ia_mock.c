#include "ia_mock.h"
#include <math.h>

/* Regression logistique de Malek (equation 2 de son rapport). */
double predict_risk(double delay, double nb_connections, double time_left,
                    double gate_distance, double security_wait)
{
    double t = 0.479
             + 0.0067 * delay
             + 0.0035 * nb_connections
             - 0.0923 * time_left
             + 0.0011 * gate_distance
             + 0.1007 * security_wait;
    return 1.0 / (1.0 + exp(-t));
}