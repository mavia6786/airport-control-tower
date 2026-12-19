#!/bin/bash
# Integration run: the real, unmodified M2 (ops_manager) -> M1 (radar_engine) -> M3 stand-in
# (tests/m3_stub_inspector) -> back to M2 on atc_cleared. Run from the top folder:  bash tools/integration_m2_m1.sh
# M2 is compiled into a temporary folder, so nothing inside m2_gates/ is created or changed.
set -u
TOP=$(cd "$(dirname "$0")/.." && pwd)
M1=$TOP/module1-242809
W=$(mktemp -d /tmp/atc_int.XXXXXX)

pkill -x radar_engine 2>/dev/null; pkill -x m3_stub_inspector 2>/dev/null; pkill -x ops_manager 2>/dev/null
rm -f /tmp/atc_flights /tmp/atc_legdone /tmp/atc_retry /tmp/atc_cleared

make -C "$M1" >/dev/null || { echo "build of module 1 failed"; exit 1; }
cp "$TOP/m2_gates/ops_manager.c" "$TOP/m2_gates/flight_schedule.txt" "$W/"
( cd "$W" && gcc -Wall -pthread ops_manager.c -o ops_manager ) || { echo "build of M2 failed"; exit 1; }

mkfifo "$W/cmd"
( cd "$M1" && exec ./radar_engine --feed "$W/feed" --legs "$W/legs" --speed ${SPEED:-8} < "$W/cmd" > "$W/engine.log" 2>&1 ) &
exec 3> "$W/cmd"
sleep 0.5
( cd "$M1" && exec ./tests/m3_stub_inspector --feed "$W/feed" --records "$W/records" --exit-after 5 > "$W/stub.log" 2>&1 ) &
sleep 0.5

echo "starting M2 (SJF) - it will send its 5 flights to M1 ..."
# M2 reads ./flight_schedule.txt and execs ./ops_manager, so it must run inside $W
( cd "$W" && ( printf '1\n'; yes '' ) | timeout 90 ./ops_manager > "$W/m2.log" 2>&1 )
echo "M2 finished (exit $?)"
sleep 1
echo QUIT >&3                      # tell the engine to shut down cleanly
exec 3>&-
sleep 1.5
pkill -x m3_stub_inspector 2>/dev/null

echo; echo "--- M2: flights sent, slots released by M3's CLEARED"
grep -E "Loaded|sent to M1|Runway slot" "$W/m2.log" | sed 's/Command (HOLD[^)]*)[^:]*: //; s/^[M2] [M2]/[M2]/'
echo; echo "--- M1: admitted and tracked"
grep -E "EV ADMIT|EV FLIGHT_TRACKED" "$W/engine.log"
echo; echo "--- M3 stand-in: merged records vs original radar feed"
grep MERGED "$W/stub.log"
echo; echo "logs are in $W"
