# SchedX — Live 5-Student Demonstration Script (`DEMONSTRATION_GUIDE.md`)

This script guides all five students through a smooth, 8–10 minute live demonstration in front of the teacher using **real commands** and **verified expected outputs**.

---

## Step 0: Boot xv6 on 1 CPU (Ibraheem)

From Ubuntu terminal (`/home/huzaifa/projects/SchedX-xv6-riscv`):
```bash
make CPUS=1 qemu
```
Wait for:
```text
xv6 kernel is booting

init: starting sh
$
```
Show available programs including all 10 SchedX binaries:
```sh
ls
```
Check initial boot baseline (original xv6 behavior):
```sh
schedctl status
```
Expected: `Active Policy : RR (xv6 baseline) (id=0)`, `RR Quantum : 1 ticks`, `Priority Aging : enabled (interval=10 ticks)`.

---

## Step 1: Priority Scheduling & Dynamic Aging (Huzaifa)

Run Priority Scheduler verification:
```sh
priotest
```
Point out to the teacher:
- `order[2]: prio=2` finishes first (`etime=7, wtime=0`), `prio=15` second (`etime=9`), `prio=28` third (`etime=12`).
- Equal-priority jobs share CPU identically (`rtime=2, wtime=4, sw=3`).
- Runtime promotion (`28 -> 1`) overtakes the medium-priority job (`etime=31` vs `39`).

Run Dynamic Priority Aging verification:
```sh
agingtest
```
Point out to the teacher:
- `sleeper pid=4 base=25 eff_after_sleep=25` (sleeping process is NOT aged).
- `mid-run low pid=8 base=14 eff=9 rtime=0 wtime=5` (waiting job boosted 5 levels while `base_prio` stays `14`, then completes alongside the high-priority hog).

---

## Step 2: MLFQ & Configurable Round Robin (Haseeb)

Run MLFQ verification:
```sh
mlfqtest
```
Point out to the teacher:
- `hog max_level=3 boosted_after_q3=1` (CPU hog demoted `Q0 -> Q1 -> Q2 -> Q3`, then periodic boost promoted it back to `Q0`).
- `io : wtime=0 stime=8` (interactive job stayed responsive with zero wait time).

Run Configurable Round Robin verification:
```sh
rrtest
```
Point out to the teacher:
- Context switches drop cleanly as quantum grows: `RR Q=1: total_switches=29` -> `RR Q=5: total_switches=6` -> `RR Q=15: total_switches=3`.
- Live quantum change (`10 -> 2 -> 6`) and early sleep work without panics.

---

## Step 3: Non-Preemptive FCFS & Live Policy Switching (Ibraheem)

Run FCFS verification:
```sh
fcfstest
```
Point out to the teacher:
- Pure CPU jobs run strictly one after another with zero timer preemption (`sw=1` each):
  - `job 0: first_run=3  etime=11 rtime=8 wtime=0  sw=1`
  - `job 1: first_run=11 etime=19 rtime=8 wtime=8  sw=1`
  - `job 2: first_run=19 etime=27 rtime=8 wtime=16 sw=1`
- Blocking on `pause(2)` hands off the CPU immediately and rejoins the ready-queue tail.

Demonstrate interactive policy switching:
```sh
schedctl mlfq 40
schedctl prio 5
schedctl rr 4
schedctl baseline
```

---

## Step 4: Process Performance Analyzer & Benchmark Comparison (Sajid)

Show live process table and controlled accounting test:
```sh
ps
ps test
```
Point out to the teacher:
- `CPU child  : cpu=11 wait=0 slp=0 resp=0 turn=11 runs=12`
- `Sleep child: cpu=0 wait=1 slp=10 resp=1 turn=11 runs=11` (`cpu + wait + slp == turn`!)

Run the Mixed-workload benchmark comparison (takes ~12s on `CPUS=1`):
```sh
schedbench mixed
```
Point out to the teacher:
- `FCFS` has the worst response time (`11.2`) and lowest utilization (`75%`) due to the convoy effect.
- `PRIO+Age` achieves the lowest turnaround (`10.2–11.0`) when priorities are known.
- `MLFQ` automatically achieves the best response time (`1.2`) and `100%` utilization without any manual priority hints.

---

## Step 5: CPU & Memory Resource Limits (Abu Bakar)

Run CPU Time Limit verification:
```sh
cpulimittest
```
Point out to the teacher:
- `[RR] limit=8 -> exit=-1 rtime=8 limit_killed=1`
- `[FCFS] limit=6 -> exit=-1 rtime=6 limit_killed=1` (stops runaway loops even under non-preemptive FCFS!).
- `sleeper (limit=5): exit=0 rtime=0 stime=12 limit_killed=0` (sleeping does not burn CPU budget).

Run Process Memory Limit verification:
```sh
memlimittest
```
Point out to the teacher:
- Eager `sbrk` beyond limit fails (`SBRK_ERROR`), shrinking reclaims headroom.
- Lazy `sbrklazy` cannot bypass the memory cap.
- `malloc()` and `exec()` respect the cap; forked children inherit it while unlimited siblings remain unaffected.

---

## Step 6: Optional SMP Concurrency Demo (Exit & Reboot on 3 CPUs)

Press **`Ctrl + A`**, then **`X`** to exit QEMU. Optionally run:
```bash
make qemu
```
Inside QEMU (`CPUS=3`):
```sh
schedctl test
```
Shows live multi-policy switching across 3 online RISC-V harts (`CPU 0`, `CPU 1`, `CPU 2`) with accurate per-CPU utilization and zero panics.
