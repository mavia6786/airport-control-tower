#!/bin/bash
# Module 1 test cases (run: make test, or bash tests/run_all.sh).
# m3_stub_inspector is a stand-in for Member 3 so that M1 can be checked alone.
cd "$(dirname "$0")/.." || exit 1
M1=$(pwd)
PASS=0; FAIL=0
W=""

ok()   { echo "  PASS  $1"; PASS=$((PASS+1)); }
bad()  { echo "  FAIL  $1"; FAIL=$((FAIL+1)); }
check(){ if eval "$2"; then ok "$1"; else bad "$1"; fi; }

wait_for() {   # wait_for <file> <regex> <seconds>
    local n=$(( $3 * 10 ))
    while [ $n -gt 0 ]; do grep -Eq "$2" "$1" 2>/dev/null && return 0; sleep 0.1; n=$((n-1)); done
    return 1
}

reset_env() {
    pkill -f "$M1/radar_engine" 2>/dev/null; pkill -f m3_stub_inspector 2>/dev/null
    pkill -x legtrack 2>/dev/null
    sleep 0.2
    rm -f /tmp/atc_flights /tmp/atc_legdone /tmp/atc_retry /tmp/atc_cleared
    W=$(mktemp -d /tmp/m1test.XXXXXX)
    mkfifo "$W/cmd"
}

# start_engine <speed> [extra engine args]; fd 3 stays open as the command channel
start_engine() {
    local sp=$1; shift
    ./radar_engine --feed "$W/feed" --legs "$W/legs" --speed "$sp" "$@" < "$W/cmd" > "$W/engine.log" 2>&1 &
    ENG=$!
    exec 3> "$W/cmd"
    wait_for "$W/engine.log" "EV READY" 5 || { bad "engine did not start"; return 1; }
}
start_stub() {
    ./tests/m3_stub_inspector --feed "$W/feed" --records "$W/records" "$@" > "$W/stub.log" 2>&1 &
    STUB=$!
    wait_for "$W/stub.log" "STUB READY" 5
}
cmd() { echo "$*" >&3; }
finish() { cmd QUIT; exec 3>&-; wait $ENG 2>/dev/null; ENGRC=$?; kill $STUB 2>/dev/null; wait $STUB 2>/dev/null; }
zombies() { ps -eo stat,comm | awk '$1 ~ /^Z/ && ($2=="legtrack" || $2=="radar_engine")' | wc -l; }

echo "== T1  Track 1 flight in 8 legs: 8 legtrack children start and finish, record complete, no zombies"
reset_env; start_engine 8 && start_stub --exit-after 1
cmd "TRACK FL901 8 32"
wait_for "$W/stub.log" "STUB MERGED FL901" 20
check "8 legtrack children started"        '[ $(grep -c "EV LEG_START FL901" "$W/engine.log") -eq 8 ]'
check "8 legs reported done"               '[ $(grep -c "EV LEG_DONE FL901" "$W/engine.log") -eq 8 ]'
check "all 8 legs verified by sha256sum"   '[ $(grep -c "STUB LEG_OK FL901" "$W/stub.log") -eq 8 ]'
check "merged record = original feed (SHA-256)" 'grep -q "STUB MERGED FL901 .* MATCH_ORIGINAL" "$W/stub.log"'
check "no zombies while running"           '[ $(zombies) -eq 0 ]'
finish
check "engine exit code 0"                 '[ $ENGRC -eq 0 ]'
check "no legtrack process left"           '! pgrep -x legtrack >/dev/null'

echo "== T2  kill -9 one legtrack child mid-track: leg re-queued, flight record still completes"
reset_env; start_engine 1 && start_stub --exit-after 1
cmd "TRACK FL902 4 32"
sleep 0.8
VICTIM=$(pgrep -f "^legtrack .*FL902" | head -1)
kill -9 "$VICTIM" 2>/dev/null
wait_for "$W/stub.log" "STUB MERGED FL902" 30
check "SIGCHLD handler saw the abnormal exit" 'grep -q "EV LEG_FAIL FL902 [0-9]* signal9" "$W/engine.log"'
check "leg was re-queued"                  'grep -q "EV LEG_REQUEUE FL902" "$W/engine.log"'
check "flight record still completes"      'grep -q "STUB MERGED FL902 .* MATCH_ORIGINAL" "$W/stub.log"'
check "no zombies"                         '[ $(zombies) -eq 0 ]'
finish

echo "== T3  flip one byte in a leg log: mismatch found, leg id sent on atc_retry, re-tracked, record correct"
reset_env; start_engine 8 && start_stub --exit-after 1 --corrupt 2
cmd "TRACK FL903 4 32"
wait_for "$W/stub.log" "STUB MERGED FL903" 30
check "mismatch detected on leg 2"         'grep -q "STUB LEG_BAD FL903 2" "$W/stub.log"'
check "M1 got the re-track request"        'grep -q "EV LEG_RETRY FL903 2 m3" "$W/engine.log"'
check "leg 2 was tracked again"            '[ $(grep -c "EV LEG_START FL903 2 " "$W/engine.log") -ge 2 ]'
check "final record equals original"       'grep -q "STUB MERGED FL903 .* MATCH_ORIGINAL" "$W/stub.log"'
finish

echo "== T4  Ctrl+C (SIGINT) during tracking: all exit, no zombies, FIFOs removed, partial files deleted"
reset_env; start_engine 1 && start_stub
cmd "TRACK FL904 6 32"
sleep 1.0
kill -INT $ENG
wait $ENG 2>/dev/null; ENGRC=$?
sleep 0.3
check "engine exited cleanly (code 0)"     '[ $ENGRC -eq 0 ]'
check "no legtrack children left"          '! pgrep -x legtrack >/dev/null'
check "no zombies"                         '[ $(zombies) -eq 0 ]'
check "no radar_engine group leader left behind" '! pgrep -x radar_engine >/dev/null'
check "atc_legdone removed"                '[ ! -e /tmp/atc_legdone ]'
check "atc_retry removed"                  '[ ! -e /tmp/atc_retry ]'
check "partial leg files deleted"          '[ -z "$(ls $W/legs 2>/dev/null)" ]'
check "every forked child was reaped"      'grep "SHUTDOWN done" "$W/engine.log" | awk "{exit !(\$4==\$5)}"'
exec 3>&-; kill $STUB 2>/dev/null

echo "== T5  Hold / Resume / Divert with process groups (setpgid + killpg)"
reset_env; start_engine 1 && start_stub
cmd "TRACK FL905 6 32"
sleep 0.7
cmd "HOLD FL905"
sleep 0.4
STOPPED=$(ps -eo stat,comm | awk '$2=="legtrack" && $1 ~ /^T/' | wc -l)
P1=$(grep -c "EV LEG_PROGRESS FL905" "$W/engine.log")
sleep 1.2
P2=$(grep -c "EV LEG_PROGRESS FL905" "$W/engine.log")
check "killpg(SIGSTOP) stopped the running children ($STOPPED stopped)" '[ $STOPPED -ge 1 ]'
check "no progress while held"             '[ $P1 -eq $P2 ]'
check "flight members share one process group" '[ $(ps -eo pgid,comm | awk "\$2==\"legtrack\" {print \$1}" | sort -u | wc -l) -le 1 ]'
cmd "RESUME FL905"
cmd "TRACK FL906 6 32"
sleep 0.6
cmd "DIVERT FL906"
sleep 0.8
check "Divert killed the whole group"      '! pgrep -f "^legtrack .*FL906" >/dev/null'
check "Divert deleted temp legs"           '[ -z "$(ls $W/legs/FL906_* 2>/dev/null)" ]'
wait_for "$W/stub.log" "STUB MERGED FL905" 40
check "resumed flight still completes"     'grep -q "STUB MERGED FL905 .* MATCH_ORIGINAL" "$W/stub.log"'
check "diverted flight never merged"       '! grep -q "STUB MERGED FL906" "$W/stub.log"'
finish

echo "== T6  Round Robin dispatch (quantum 4 KB): every 16 KB leg is cut into 4 slices"
reset_env; start_engine 8 && start_stub --exit-after 1
cmd "POLICY RR 4"
cmd "TRACK FL907 4 32"
wait_for "$W/stub.log" "STUB MERGED FL907" 30
check "16 slices for 4 legs"               '[ $(grep -c "EV LEG_START FL907" "$W/engine.log") -eq 16 ]'
check "record equals original"             'grep -q "STUB MERGED FL907 .* MATCH_ORIGINAL" "$W/stub.log"'
finish

echo "== T7  never more than 4 radar tracks at once (semaphore)"
reset_env; start_engine 1 && start_stub
cmd "TRACK FL908 12 32"
MAXRUN=0
for i in 1 2 3 4 5 6 7 8; do
    sleep 0.3
    N=$(pgrep -x legtrack | wc -l); [ $N -gt $MAXRUN ] && MAXRUN=$N
done
check "max parallel legtrack = 4 (saw $MAXRUN)" '[ $MAXRUN -eq 4 ]'
finish

echo "== T8  atc_flights accepts the M2 build format and the spec format"
reset_env; start_engine 8 && start_stub --exit-after 2
echo "FL909 5 2" > /tmp/atc_flights
echo "FL910 CALL910 3 1 64" > /tmp/atc_flights
wait_for "$W/stub.log" "STUB MERGED FL910" 30
check "M2 record (id service tokens) admitted" 'grep -q "EV ADMIT FL909 FL909 5 2 64" "$W/engine.log"'
check "spec record (5 fields) admitted"    'grep -q "EV ADMIT FL910 CALL910 3 1 64" "$W/engine.log"'
check "both records merged correctly"      '[ $(grep -c "MATCH_ORIGINAL" "$W/stub.log") -eq 2 ]'
finish

echo "== T9  Hold / Resume / Divert also arrive on atc_flights (M2 -> M1 control lines)"
reset_env; start_engine 1 && start_stub --exit-after 1
cmd "TRACK FL911 4 32"
sleep 0.7
echo "HOLD FL911" > /tmp/atc_flights
sleep 0.5
check "HOLD line on the FIFO stopped the flight" 'grep -q "EV HOLD FL911" "$W/engine.log"'
echo "RESUME FL911" > /tmp/atc_flights
wait_for "$W/stub.log" "STUB MERGED FL911" 30
check "RESUME line on the FIFO let it finish" 'grep -q "STUB MERGED FL911 .* MATCH_ORIGINAL" "$W/stub.log"'
cmd "TRACK FL912 4 32"
sleep 0.5
echo "DIVERT FL912" > /tmp/atc_flights
sleep 0.6
check "DIVERT line on the FIFO diverted the flight" 'grep -q "EV DIVERT FL912" "$W/engine.log"'
finish

reset_env >/dev/null 2>&1
rm -rf /tmp/m1test.*
echo
echo "RESULT: $PASS passed, $FAIL failed"
[ $FAIL -eq 0 ]
