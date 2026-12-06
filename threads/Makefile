CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -pthread -I../sync
SYNC    = ../sync

all: airport

airport: smart_airport_threads.c $(SYNC)/gates.c $(SYNC)/gates.h
	$(CC) $(CFLAGS) smart_airport_threads.c $(SYNC)/gates.c -o airport

clean:
	rm -f airport *.o