
# Top-level Makefile: builds every module and the Qt window.
#   make            build M1 + M2 + M3 + the Qt GUI (build/atc_gui)
#   make m1         only Module 1 (module1-242809)
#   make test       Module 1 test cases (8 legs, kill -9, flipped byte, Ctrl+C, hold/divert ...)
#   make experiments  rerun the M6 and extra-feature experiments of Module 1 and redraw the graphs
#   make run        start the Qt window
#   make clean
# The folder names m2_gates and m3_weather are the other members' own modules and are
# built exactly as they have always been built (see .github/workflows/m2-build.yml).

CC ?= gcc

all: m1 m2 m3 gui

m1:
	$(MAKE) -C module1-242809

m2:
	cd m2_gates && $(CC) -Wall -Wextra -pthread ops_manager.c arrival_queue.c -o ops_manager
	cd m2_gates && $(CC) -Wall -Wextra groundcrew.c -o groundcrew

m3:
	cd m3_inspector && $(CC) -Wall -Wextra -pthread inspector.c -o inspector
	cd m3_inspector && $(CC) -Wall -Wextra buffer_exp.c -o buffer_exp

gui:
	mkdir -p build
	cd build && cmake .. && $(MAKE)

test: m1
	$(MAKE) -C module1-242809 test

experiments: m1
	$(MAKE) -C module1-242809 experiments

run: all
	./build/atc_gui

clean:
	$(MAKE) -C module1-242809 clean
	rm -f m2_gates/ops_manager m2_gates/groundcrew m3_inspector/inspector m3_inspector/buffer_exp
	rm -rf build

.PHONY: all m1 m2 m3 gui test experiments run clean
