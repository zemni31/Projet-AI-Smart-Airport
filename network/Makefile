CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -pthread
LDFLAGS = -pthread

NODES   = node_a node_b node_c node_p
BENCH   = bench_server bench

all: $(NODES) $(BENCH)

node_a: node_a.c net.c net.h
	$(CC) $(CFLAGS) node_a.c net.c -o $@ $(LDFLAGS)

node_b: node_b.c net.c ia_mock.c net.h ia_mock.h
	$(CC) $(CFLAGS) node_b.c net.c ia_mock.c -o $@ $(LDFLAGS) -lm

node_c: node_c.c net.c ../sync/gates.c net.h ../sync/gates.h
	$(CC) $(CFLAGS) node_c.c net.c ../sync/gates.c -o $@ $(LDFLAGS)

node_p: node_p.c net.c net.h
	$(CC) $(CFLAGS) node_p.c net.c -o $@ $(LDFLAGS)

bench_server: bench_server.c net.c net.h
	$(CC) $(CFLAGS) bench_server.c net.c -o $@ $(LDFLAGS)

bench: bench.c net.c net.h
	$(CC) $(CFLAGS) bench.c net.c -o $@ $(LDFLAGS)

clean:
	rm -f $(NODES) $(BENCH) test_utils test_json test_server test_client test_ia test_rpc_server test_rpc_client test_node_b test_node_c *.o

.PHONY: all clean