#include <stdio.h>
#include "gates.h"

int main(void)
{
    gates_init();
    gate_set_unavailable(gate_id_from_name("G12"));

    int a = reserve_gate("TU701");
    int b = reserve_gate("TU702");
    printf("TU701 -> %s, TU702 -> %s (attendu G15 puis G18)\n",
           gate_name(a), gate_name(b));

    release_gate(a);
    int c = reserve_gate("TU703");
    printf("TU703 -> %s (attendu G15)\n", gate_name(c));

    gates_destroy();
    return 0;
}