CC      ?= gcc
CFLAGS  ?= -O2 -g -Wall -Wextra -std=gnu11
LDLIBS_E = -lpthread

BINS = radar_engine legtrack sched_sim pg_exp tests/m3_stub_inspector

all: $(BINS)

radar_engine: radar_engine.c sha256.c sha256.h atc_m1.h
	$(CC) $(CFLAGS) -o $@ radar_engine.c sha256.c $(LDLIBS_E)

legtrack: legtrack.c
	$(CC) $(CFLAGS) -o $@ legtrack.c

sched_sim: sched_sim.c atc_m1.h
	$(CC) $(CFLAGS) -o $@ sched_sim.c

pg_exp: pg_exp.c
	$(CC) $(CFLAGS) -o $@ pg_exp.c

tests/m3_stub_inspector: tests/m3_stub_inspector.c sha256.c sha256.h atc_m1.h
	$(CC) $(CFLAGS) -o $@ tests/m3_stub_inspector.c sha256.c

test: all
	bash tests/run_all.sh

experiments: sched_sim pg_exp
	./sched_sim
	./pg_exp
	python3 tools/plot_m6.py
	python3 tools/plot_pgroup.py

clean:
	rm -f $(BINS) *.o

.PHONY: all test experiments clean
