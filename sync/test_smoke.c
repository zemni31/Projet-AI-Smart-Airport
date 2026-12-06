#include <stdio.h>
#include <assert.h>
#include "gates.h"

int main(void)
{
    gates_init();
    int g12 = gate_id_from_name("G12");
    int g15 = gate_id_from_name("G15");

    assert(gate_get_state(g12) == GATE_FREE);
    gate_set_unavailable(g12);
    assert(gate_get_state(g12) == GATE_UNAVAILABLE);
    assert(gate_get_state(g15) == GATE_FREE);
    assert(gate_get_state(-1) == GATE_UNAVAILABLE);
    assert(gate_get_state(NB_GATES) == GATE_UNAVAILABLE);

    int a = reserve_gate("TU701");
    int b = reserve_gate("TU702");
    assert(gate_get_state(a) == GATE_RESERVED);
    assert(gate_get_state(b) == GATE_RESERVED);
    printf("TU701 -> %s, TU702 -> %s (attendu G15 puis G18)\n",
           gate_name(a), gate_name(b));

    release_gate(a);
    assert(gate_get_state(a) == GATE_FREE);
    int c = reserve_gate("TU703");
    assert(gate_get_state(c) == GATE_RESERVED);
    printf("TU703 -> %s (attendu G15)\n", gate_name(c));
    printf("gate_get_state() : OK (FREE, RESERVED, UNAVAILABLE, hors bornes)\n");

    gates_destroy();
    return 0;
}