#!/bin/bash
# Turns the Module 1 work into small, clearly named commits (one logical step each) under YOUR
# git identity, then rebuilds patches/member1.patch the way the project instructions ask.
# Run from the top folder of the repository, after setting your identity:
#
#   git config user.name  "Mavia Chaudhary (242809)"
#   git config user.email "<the e-mail of your GitHub account>"
#   bash tools/commit_m1.sh            # makes the commits locally
#   git push                           # you push; nothing is pushed by this script
#
# It never rewrites history, never uses --force and never sets a commit date.
# Tip: if you can, run it in a few sittings (comment out steps with `exit`) so the dates of the
# commits show the real order of work. Commit dates are checked.
set -e
cd "$(git rev-parse --show-toplevel)"

NAME=$(git config user.name || true); MAIL=$(git config user.email || true)
if [ -z "$NAME" ] || [ -z "$MAIL" ]; then echo "set git user.name and user.email first (see top of this file)"; exit 1; fi
echo "committing as: $NAME <$MAIL>"
case "$NAME" in *"("*")"*) ;; *) echo "note: the instructions want 'Name (RegNo)', e.g. Mavia Chaudhary (242809)";; esac

c() { # c "message" path...
    local msg=$1; shift
    git add -A -- "$@" 2>/dev/null || true
    if git diff --cached --quiet; then echo "  (nothing new for: $msg)"; else git commit -q -m "$msg" && echo "  committed: $msg"; fi
}

# ---- 0. xv6: first the untouched source (the start point of the patches)
if [ -d xv6 ] && ! git log --oneline -- xv6 | grep -q "xv6: original source"; then
    if git ls-files --error-unmatch xv6/proc.c >/dev/null 2>&1; then :; else
        patch -R -p1 -E < patches/member1.patch >/dev/null     # go back to the pristine xv6
        c "xv6: original source" xv6
        patch -p1 < patches/member1.patch >/dev/null            # apply Member 1's change again
    fi
fi
XV6_START=$(git log --format=%H --grep="^xv6: original source" -n 1 || true)

# ---- 1. xv6 (Member 1: setpriority)
c "xv6: add priority level to struct proc (default 5, fork inherits)" xv6/proc.h
c "xv6: scheduler picks the RUNNABLE process with the highest level, round robin inside a level; add setpriority()" xv6/proc.c xv6/defs.h
c "xv6: wire the setpriority system call (number 22)" xv6/syscall.h xv6/syscall.c xv6/sysproc.c xv6/user.h xv6/usys.S
c "xv6: add prio_test (three busy children, prints the finish order)" xv6/prio_test.c xv6/Makefile

# ---- 2. Module 1 (C code)
c "module1: remove the old runway controller (replaced by the radar tracking engine)" m1_runway
c "module1: add shared constants and a SHA-256 implementation for leg checksums" module1-242809/atc_m1.h module1-242809/sha256.c module1-242809/sha256.h
c "module1: add legtrack, the per-leg child (copies a slice of the radar feed at its bandwidth share, progress on a pipe)" module1-242809/legtrack.c
c "module1: add radar_engine (flight and leg table, FIFO intake, dispatcher with semaphore, SIGCHLD reaper, detached watchers, process groups, clean SIGINT)" module1-242809/radar_engine.c
c "module1: add m3_stub_inspector (test double of M3) and the test cases for 8 legs, kill -9, flipped byte, Ctrl+C, hold/divert" module1-242809/tests
c "module1: add FCFS vs Round Robin experiment (sched_sim) and its graph" module1-242809/sched_sim.c module1-242809/tools/plot_m6.py graphs/m6_m1_results.csv graphs/m6_m1_graph.png
c "module1: add killpg vs one-signal-per-child experiment (pg_exp) and its graph" module1-242809/pg_exp.c module1-242809/tools/plot_pgroup.py graphs/extra_pgroup_results.csv graphs/extra_pgroup_graph.png
c "module1: add Makefile and README with the design notes" module1-242809/Makefile module1-242809/README.md

# ---- 3. Qt window and M1 tab
c "app: add the data model that parses the engine's EV lines" app/radar_model.h
c "app: add radar scope, route map, leg cards, gauges, line charts and the FIFO diagram" app/radar_widgets.h
c "app: add the Radar Legs tab (engine control, track / hold / resume / divert / retry, charts)" app/radartab.h
c "app: shared main window with clean SIGINT shutdown; CMake and qmake project; remove the old M1 tab" app/main.cpp app/atc_gui.pro CMakeLists.txt gui/main.cpp gui/runwaytab.h

# ---- 4. shared files
c "extra-feature: describe Hold / Resume / Divert by process group and the three members' parts" extra-feature
c "tools: add the M2 -> M1 -> M3 stand-in integration script and this commit helper" tools/integration_m2_m1.sh tools/commit_m1.sh
c "build: top-level Makefile, .gitignore for build output" Makefile .gitignore
c "docs: README with build, run, test and interface description" README.md
c "docs: audit of Module 1 against the specification, team status, final report" report

# ---- 5. patches exactly as the instructions say (needs the xv6 start commit)
if [ -n "${XV6_START:-}" ]; then
    mkdir -p patches
    FIRST=$(git config user.name | sed 's/ (.*//')
    git format-patch "$XV6_START"..HEAD --author="$FIRST" --stdout -- xv6/ > patches/member1.patch
    git diff "$XV6_START" HEAD -- xv6/ > patches/combined.patch
    c "patches: member1.patch (setpriority) and combined.patch generated with git format-patch / git diff" patches
fi

echo; git log --oneline | head -30
echo; echo "now:  git push"
