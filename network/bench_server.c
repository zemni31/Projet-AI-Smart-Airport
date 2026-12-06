/* Serveur de mesure : recoit et acquitte chaque message via net.c. */
#include "net.h"
#include <stdio.h>

static int noop(const message_t *m, void *ctx)
{
    (void)m;
    (void)ctx;
    return 0;
}

int main(void)
{
    log_msg("BENCH", "serveur de mesure pret sur le port %d", PORT_BENCH);
    return serve(PORT_BENCH, noop, NULL);
}