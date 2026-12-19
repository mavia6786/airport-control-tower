# RUNBOOK – Mavia (M1) – VMware se submission tak, step by step

Yeh file sirf tumhare liye hai (Roman Urdu). Har step me pehle command, phir yeh likha hai ke kya dikhna chahiye.
Agar kuch alag dikhe to us step par ruk jao aur mujhe woh output bhejo.

## 0. Zip me kya hai

`airport-control-tower/` = tumhara poora repo (andar `.git` bhi hai, remote = tumhara GitHub repo).
Naya kaam abhi **commit nahi hua** (sirf files badli hain). Commit tum khud karogi (step 8), apne account se.

| Folder / file | Kya hai |
|---|---|
| `module1-242809/` | tumhara M1: `radar_engine.c`, `legtrack.c`, `sha256.c`, tests, experiments |
| `app/` | Qt window + M1 ka heavy tab (radar scope, route map, leg cards, charts) |
| `xv6/` | xv6 + tumhara `setpriority` + `prio_test` |
| `patches/` | `member1.patch`, `combined.patch` |
| `graphs/` | M1 ke 2 graphs (csv + png) |
| `report/` | `final_report.pdf`, `M1_audit.pdf` (spec se comparison), `TEAM_STATUS.pdf` (har member ka kaam / kya baqi hai), yeh runbook |
| `tools/` | `commit_m1.sh` (chhote chhote commits), `integration_m2_m1.sh` |
| `m2_gates/`, `m3_weather/`, `gui/gatestab.h`, `gui/weathertab.h` | **bilkul untouched** (Khubaib / Anzar ka kaam) |

## 1. VMware me Ubuntu

* Ubuntu 22.04 ya 24.04 Desktop ki VM banao. Minimum: 2 CPU, 4 GB RAM, 25 GB disk.
* VM ke andar: `sudo apt update && sudo apt install -y open-vm-tools-desktop` phir restart (copy/paste aur screen size ke liye).
* GUI VM me slow ho to window ke left panel me **Effects** button dabao (MAX -> BALANCED -> LOW).

## 2. Zip VM me lao aur kholo

Zip ko drag & drop karo ya shared folder se copy karo. Phir terminal me:

```bash
cd ~
unzip airport-control-tower_M1_final.zip
cd airport-control-tower
ls
```

`ls` me `README.md Makefile app module1-242809 xv6 ...` dikhna chahiye.

## 3. Packages

```bash
sudo apt update
sudo apt install -y build-essential cmake git qtbase5-dev python3-matplotlib python3-reportlab qemu-system-x86 gh
```

## 4. Build (sab kuch)

```bash
make
```

Aakhir me `Built target atc_gui` aur koi `error` nahi. (M3 ke `weather_mgr.c` ki 2 warnings aati hain, woh Anzar ki file hai, ignore.)
Sirf apna M1: `make m1`.

## 5. Pehle test chalao (GUI se pehle)

```bash
make test
```

Aakhir me yeh line: `RESULT: 39 passed, 0 failed`. (Isme 9 test cases hain: 8 legs, kill -9, flipped byte, Ctrl+C, hold/divert, RR, 4-track limit ...)
Agar kuch FAIL ho to chalao: `pkill -9 -x radar_engine; pkill -9 -x legtrack; rm -f /tmp/atc_*` aur dobara `make test`.

## 6. GUI chalao (yeh demo wali cheez hai)

```bash
make run
```

Window me tab **Radar Legs (M1)**:

1. **Start** dabao -> upar right me `ENGINE ONLINE` aur radar scope ghoomta hai.
2. **8-leg test** dabao -> route map me plane chalta hai, har leg ka card (progress bar) bharta hai, gauge `x / 4`.
3. **3 x 6 legs** -> 3 flights ek saath (spec ka group test: "3 flights of 6 legs").
4. Flight select karo (table me click) phir **Hold** -> legs ice-blue, progress ruk jati hai; **Resume** -> chal parta hai; **Divert** -> flight cancel, temp legs delete.
5. **kill -9 a running leg** -> `Leg failures 1`, leg phir queue me, flight phir bhi complete (spec ka M1 test).
6. **Start M3 stand-in inspector** (checkbox "corrupt leg 2 once" ke sath) -> leg 2 mismatch, `atc_retry`, dobara track, record `merged OK`.
   (Yeh stand-in sirf test double hai, asli M3 nahi; viva/demo me bol dena ke asli M3 inspector Anzar ka hai.)
7. **Round Robin** select karke **Apply** -> har leg 4 KB ke slices me kat-ta hai (Event log me `LEG_SLICE`).
8. Tabs: **Event log**, **M6: FCFS vs Round Robin** (graph), **Extra: killpg vs one by one** (graph), **Module links (FIFOs)** (M2-M1-M3 diagram, packets).
9. **Stop (Ctrl+C)** -> engine clean exit. Check: `ps aux | grep -E "legtrack|radar_engine"` me kuch nahi, `ls /tmp/atc_*` me `atc_legdone`/`atc_retry` nahi.

Terminal se Ctrl+C (jahan `make run` chala): window band, koi zombie nahi.

## 7. xv6

```bash
cd xv6
make qemu CPUS=1
```

QEMU me `$` prompt par likho `prio_test`. Dikhna chahiye:

```
prio_test: finish order  1st=high  2nd=medium  3rd=low
prio_test: PASS (strict order high, medium, low)
```

QEMU se bahar: `Ctrl-A` phir `x`. (`CPUS=2` me high/medium saath chalte hain, tab sirf "low finished last" PASS hota hai.)
Apna kaam: `xv6/proc.c` (scheduler + `setpriority`), `proc.h`, `sysproc.c`, `syscall.*`, `user.h`, `usys.S`, `prio_test.c`.

## 8. Experiments VM par dobara chalao (recommended)

Graphs abhi WSL ke numbers hain. VM par:

```bash
make experiments
```

~4 minute lagte hain. Phir `graphs/m6_m1_graph.png` aur `graphs/extra_pgroup_graph.png` naye ban jate hain; unhe commit kar do.
Report me wohi graph ke numbers dobara dekh lo (`report/final_report.md` section 2.7 aur 6) – jahan numbers likhe hain unhe naye csv se badal do,
phir `python3 report/md2pdf.py report/final_report.md`.

## 9. M2 + M1 ek saath (terminal se)

```bash
bash tools/integration_m2_m1.sh
```

Khubaib ka asli `ops_manager` (untouched), tumhara M1, aur M3 ka stand-in. Dikhna chahiye: 5 flights `sent to M1`, 5 `CLEARED. Runway slot released.`, 5 `MATCH_ORIGINAL`.

## 10. Git: apne commits

Spec ke mutabiq naam me reg no:

```bash
git config user.name  "Mavia Chaudhary (242809)"
git config user.email "<tumhare GitHub account wali email>"
git status | head
git remote -v
```

`git status` me tumhari nayi files `Untracked`/`modified` dikhengi, `m2_gates`/`m3_weather` ke andar **kuch nahi** hona chahiye.

```bash
git pull                      # pehle doston ka kaam lo
bash tools/commit_m1.sh       # ~25 chhote commits, saaf messages, tumhare naam se
git log --oneline | head -30
git push
```

Zaroori baatein (instructions se):
* Commit dates asli hone chahiye – script koi date set nahi karta. Agar waqt ho to script ko 2-3 baar me chalao (beech me `exit` laga do) taake commits ek hi minute me na hon. Aaj saare commits ek din ke honge, instructor history parhega: viva me poochh sakta hai. Jhooth mat bolna, bas bata do ke code ko restructure kiya.
* `git push --force`, rebase, squash, repo delete – kuch nahi.
* Agar `git push` login mange: `gh auth login` (GitHub CLI) ya personal access token.
* Tumhare commit me doosron ka folder nahi hona chahiye (pehle ek commit `bc048ff` "Complete Member 2 ..." tumhare naam se hai – ab aisa mat karna).

## 11. Doston ko kya bolna hai (TEAM_STATUS.pdf bhej do)

* **Khubaib**: `ops_manager` M1 ke sath chal raha hai (test ho chuka). Baaki: FIFOs `unlink` at exit, custom stack size thread, EPIPE test, Queue tab, `setquota` + `quota_test` (syscall no. 23), Hold/Resume/Divert buttons -> `HOLD id` wagairah `/tmp/atc_flights` par likhna, `arrival_queue.c.`/`.h.` (naam ke end me dot) rename.
* **Anzar**: Spec ka M3 = Inspector & Clearance. Repo me abhi weather/slot manager hai. Chahiye: `/tmp/atc_legdone` parhna (`id leg tempfile sha256 nlegs`), `sha256sum` child, `atc_retry` / `atc_cleared` likhna, merge + FIFO vs LRU, Inspect & Clear tab, `getexittime` (syscall 24) + `exit_test`.
* Dono ko: `module2-242806/`, `module3-242824/` folder names, apni `patches/memberN.patch`, report ke apne chapters (3 aur 4) theek karna.

## 12. Final submission (instructions ka Step 1-3)

Sab ke push karne ke baad, ek member (jis ke paas repo ka admin hai):

```bash
git pull
git tag final-submission
git push origin final-submission
git rev-parse HEAD               # 40 character hash copy karo
cd ..
zip -r G18-final.zip airport-control-tower -x "*/build/*"      # .git andar rahega
```

Classroom par har member 4 cheezein dega: repo link, 40-char commit hash, `G18-final.zip`, report PDF (`report/final_report.pdf`).
Private comment me: naam, reg no, module (Member 1). Tag ke baad force-push / repo delete / private mat karna.

## 13. Demo day (15 min) – tumhara hissa

* Pehle se: repo clone + `git checkout final-submission`, `make`, xv6 `make qemu` boot, graphs khule.
* 2-6 min: GUI me 3 flights x 6 legs, teeno tabs update, phir Ctrl+C.
* Individual 3 min: `prio_test` chalao, phir apne code se sawal.

Viva me ye sawal aa sakte hain (jawab `module1-242809/README.md` aur `report/final_report.pdf` section 2 me hain):

1. Sentinel process kyun? (group ka leader; group tab khatam jab aakhri member exit ho.)
2. SIGCHLD handler me kya karte ho, aur agar child pid register hone se pehle mar jaye? (orphan table + compare-and-swap.)
3. Semaphore 4 kyun, mutex kis cheez ko bachata hai? (parallel radar tracks; `tbl` = flight/leg table + ready queue.)
4. Watcher thread detached kyun? (koi join nahi karta, khud khatam hota hai.)
5. Round Robin kaise banaya bina process roke? (har slice ek `legtrack` child; offset se resume.) Graph me RR ka waiting time zyada kyun? (har slice ka fork+exec cost; faida response time me.)
6. Hold/Resume/Divert kaise? (`killpg` SIGSTOP/SIGCONT/SIGTERM; Divert me SIGCONT bhi.)
7. `kill -9` par kya hota hai? (handler `signal9` dekhta hai, leg last confirmed byte se re-queue, max 3 baar.)
8. Ctrl+C par? (SIGINT flag -> killpg sab groups -> reap -> FIFOs unlink -> partial files delete.)
9. xv6: scheduler ka loop samjhao; `setpriority` kab -1 deta hai? (level 0-10 ke bahar ya pid nahi mila.)

## 14. Jo main verify NAHI kar saka (honest list)

* VMware ke andar chala kar nahi dekha (WSL + Qt offscreen par chalaya, screenshots liye).
* Asli mouse se GUI nahi dabaya – isliye step 6 pura khud ek baar karo.
* Asli M3 inspector repo me hai hi nahi, isliye M1 ka M3 side stand-in se test hua.
* Graph ke numbers WSL1 ke hain (wahan `fork` slow hai).
