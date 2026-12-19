
# Top-level Makefile: builds every module and the Qt window.

CC ?= gcc

all: m1 m2 m3 gui

m1:
	$(MAKE) -C module1-242809

m2:
	cd m2_gates && $(CC) -Wall -Wextra -pthread ops_manager.c arrival_queue.c -o ops_manager
	cd m2_gates && $(CC) -Wall -Wextra groundcrew.c -o groundcrew

m3:
	cd m3_weather && $(CC) -Wall -Wextra wxgen.c -o wxgen
	cd m3_weather && $(CC) -Wall -Wextra -pthread weather_mgr.c -o weather_mgr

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
	rm -f m2_gates/ops_manager m2_gates/groundcrew m3_weather/wxgen m3_weather/weather_mgr
	rm -rf build

.PHONY: all m1 m2 m3 gui test experiments run clean
