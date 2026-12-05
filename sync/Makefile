CC     = gcc
CFLAGS = -Wall -Wextra -pthread -O0
BINS   = test_smoke test_sans test_avec test_bus test_timeout test_scenario

.PHONY: all clean demo

all: $(BINS)

test_smoke: test_smoke.c gates.c gates.h
	$(CC) $(CFLAGS) -o $@ test_smoke.c gates.c

test_sans: test_sans_sync.c
	$(CC) $(CFLAGS) -o $@ test_sans_sync.c

test_avec: test_avec_sync.c gates.c gates.h
	$(CC) $(CFLAGS) -DRACE_DELAY_US=200 -o $@ test_avec_sync.c gates.c

test_bus: test_bus.c
	$(CC) $(CFLAGS) -o $@ test_bus.c

test_timeout: test_timeout.c gates.c gates.h
	$(CC) $(CFLAGS) -o $@ test_timeout.c gates.c

test_scenario: test_scenario.c gates.c gates.h
	$(CC) $(CFLAGS) -o $@ test_scenario.c gates.c

demo: all
	./test_smoke
	./test_sans
	./test_avec
	./test_bus sans
	./test_bus avec
	timeout 10 ./test_timeout
	./test_scenario

clean:
	rm -f *.o $(BINS)