CC      = gcc
CFLAGS  = -O2 -Wall -Wextra
BINS    = sched_sim ai_sched

.PHONY: all demo results figures clean

all: $(BINS)

sched_sim: sched_sim.c
	$(CC) $(CFLAGS) -o $@ sched_sim.c -lm

ai_sched: ai_sched.c
	$(CC) $(CFLAGS) -o $@ ai_sched.c

demo: all
	./sched_sim
	./ai_sched
	./ai_sched 5

# CSV + figures PNG dans results/ (matplotlib requis)
results: all
	mkdir -p results
	./sched_sim --csv results > results/sched_sim.txt
	./ai_sched 0 --csv results > results/ai_sched.txt
	python3 plot_sched.py results

clean:
	rm -f $(BINS)
