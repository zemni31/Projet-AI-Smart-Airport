#include <stdio.h>
#include <assert.h>
#include "gates.h"

static const char *state_str(gate_state_t s)
{
       switch (s)
       {
       case GATE_FREE:
              return "FREE";
       case GATE_RESERVED:
              return "RESERVED";
       case GATE_UNAVAILABLE:
              return "UNAVAILABLE";
       }
       return "UNKNOWN";
}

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
       assert(gate_get_state(g15) == GATE_FREE);
       printf("[Init]  G15=%s | Invariant : %s\n",
              state_str(gate_get_state(g15)),
              gates_check_invariant() ? "OK" : "VIOLE");

       /* 10h06 : G12 devient indisponible (était occupée par TU701) */
       gate_set_unavailable(g12);
       assert(gate_get_state(g12) == GATE_UNAVAILABLE);
       printf("[10h06] G12=%s | Invariant : %s\n",
              state_str(gate_get_state(g12)),
              gates_check_invariant() ? "OK" : "VIOLE");

       /* 10h08 : TU701 (urgent) choisit G18 (risque 0.62 < 0.87) et déplace TU702 vers G15 */
       int rc = displace_gate(g18, g15, "TU701");
       printf("[10h08] displace(G18 -> G15, TU701) rc=%d (attendu 0) | Invariant : %s\n",
              rc, gates_check_invariant() ? "OK" : "VIOLE");

       /* 10h09 : vérification des états et propriétaires des 4 portes */
       assert(gate_get_state(g12) == GATE_UNAVAILABLE);
       assert(gate_get_state(g15) == GATE_RESERVED);
       assert(gate_get_state(g18) == GATE_RESERVED);
       assert(gate_get_state(g20) == GATE_RESERVED);
       printf("[10h09] Etat final des portes :\n");
       printf("  G12 -> %-5s [%s] (attendu NONE / UNAVAILABLE)\n",
              gate_owner(g12, owner, sizeof(owner)), state_str(gate_get_state(g12)));
       printf("  G15 -> %-5s [%s] (attendu TU702 / RESERVED)\n",
              gate_owner(g15, owner, sizeof(owner)), state_str(gate_get_state(g15)));
       printf("  G18 -> %-5s [%s] (attendu TU701 / RESERVED)\n",
              gate_owner(g18, owner, sizeof(owner)), state_str(gate_get_state(g18)));
       printf("  G20 -> %-5s [%s] (attendu TU703 / RESERVED)\n",
              gate_owner(g20, owner, sizeof(owner)), state_str(gate_get_state(g20)));

       /* Surcharge : plus aucune porte libre */
       int r = reserve_gate_timed("TU704", 50);
       printf("[Surcharge] TU704 -> %s (attendu NONE) | Invariant : %s\n",
              gate_name(r), gates_check_invariant() ? "OK" : "VIOLE");

       gates_destroy();
       return 0;
}