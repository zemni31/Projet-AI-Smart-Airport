#include <stdio.h>
#include "gates.h"

int main(void)
{
    char owner[FLIGHT_ID_LEN];

    gates_init();
    int g12 = gate_id_from_name("G12");
    int g15 = gate_id_from_name("G15");
    int g18 = gate_id_from_name("G18");
    int g20 = gate_id_from_name("G20");

    /* Planning initial : G12, G18, G20 réservées, seule G15 est libre */
    reserve_specific_gate(g12, "TU701");
    reserve_specific_gate(g18, "TU702");
    reserve_specific_gate(g20, "TU703");
    printf("[Init]  Invariant : %s\n", gates_check_invariant() ? "OK" : "VIOLE");

    /* 10h06 : G12 devient indisponible (était occupée par TU701) */
    gate_set_unavailable(g12);
    printf("[10h06] G12 indisponible | Invariant : %s\n",
           gates_check_invariant() ? "OK" : "VIOLE");

    /* 10h08 : TU701 (urgent) choisit G18 (risque 0.62 < 0.87) et déplace TU702 vers G15 */
    int rc = displace_gate(g18, g15, "TU701");
    printf("[10h08] displace(G18 -> G15, TU701) rc=%d (attendu 0) | Invariant : %s\n",
           rc, gates_check_invariant() ? "OK" : "VIOLE");

    /* 10h09 : vérification des propriétaires des 4 portes */
    printf("[10h09] Etat final des portes :\n");
    printf("  G12 -> %s (attendu NONE)\n", gate_owner(g12, owner, sizeof(owner)));
    printf("  G15 -> %s (attendu TU702)\n", gate_owner(g15, owner, sizeof(owner)));
    printf("  G18 -> %s (attendu TU701)\n", gate_owner(g18, owner, sizeof(owner)));
    printf("  G20 -> %s (attendu TU703)\n", gate_owner(g20, owner, sizeof(owner)));

    /* Surcharge : plus aucune porte libre */
    int r = reserve_gate_timed("TU704", 50);
    printf("[Surcharge] TU704 -> %s (attendu NONE) | Invariant : %s\n",
           gate_name(r), gates_check_invariant() ? "OK" : "VIOLE");

    gates_destroy();
    return 0;
}