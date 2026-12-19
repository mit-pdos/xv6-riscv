# SchedX — Verified Build, Boot & Test Results (`TEST_RESULTS.md`)

All results below are **actual observed outputs** recorded from clean builds and QEMU runs on WSL2 Ubuntu 24.04 (`qemu-system-riscv64`, `riscv64-unknown-elf-gcc`, `-Wall -Werror`). No results are fabricated.

---

## 1. Clean Build Verification

- **Commands:** `make clean && make kernel/kernel fs.img`
- **Outcome:** **PASS** (exit code `0`, **0 compiler warnings** under `-Wall -Werror`).
- **Filesystem Image:** `1469 / 2000` blocks allocated in `fs.img` (20 stock xv6 binaries + 10 SchedX binaries).

---

## 2. Stock xv6 Baseline Regression (`./test-xv6.py -q usertests`)

- **Environment:** QEMU `CPUS=3` (default SMP), boot default `SCHED_RR (Q=1)`, `cpu_limit = 0`, `mem_limit = 0`.
- **Outcome:** **PASS — `ALL TESTS PASSED`** (including `copyin`, `copyout`, `rwsbrk`, `exectest`, `pipezero`, `pipe1`, `killstatus`, `preempt`, `exitwait`, `reparent`, `forkforkfork`, `forktest`, `sbrkbasic`, `sbrkmuch`, `sbrkfail`, `lazy_alloc`, `lazy_unmap`, `lazy_copy`, `lazy_sbrk`).

---

## 3. All Ten SchedX Module Suites (Post-Audit Clean Run)

| Module | Test Command | CPUs | Runtime | Actual Key Observations | Status |
| :--- | :--- | :---: | :---: | :--- | :---: |
| **M01** Priority | `priotest` | 1 | 6.9s | Reverse-spawned `prio 28,15,2` finished in exact order `etime=7 (wtime=0) -> etime=9 (wtime=3) -> etime=12 (wtime=5)`; equal-prio exact 1:1:1 (`rtime=2, wtime=4, sw=3`); live promotion `28->1` overtook `prio=15` (`etime=31` vs `39`) | **PASS** |
| **M02** Aging | `agingtest` | 1 | 6.7s | Sleeper `base=25` stayed `eff=25`; `base=14` boosted to `eff=9` after 5 wait ticks while preserving `base=14`, and completed alongside `prio=4` hog (`etime=52`) | **PASS** |
| **M03** MLFQ | `mlfqtest` | 1 | 9.3s | CPU hog reached `max_level=3` and periodic boost returned it to `Q0` (`boosted_after_q3=1`); interactive sleeper had `wtime=0`; live switch `MLFQ->PRIO->RR->MLFQ` preserved `rtime` | **PASS** |
| **M04** Config RR | `rrtest` | 1 | 17.0s | Context switches scaled `Q=1: 29 -> Q=5: 6 -> Q=15: 3` with balanced `rtime`; live switch `10->2->6` & early sleep passed | **PASS** |
| **M05** FCFS | `fcfstest` | 1 | 5.1s | 3 CPU jobs created at `ctime=3` ran strictly serially `[3..11]`, `[11..19]`, `[19..27]` with `sw=1` each; `pause(2)` sleeper rejoined tail | **PASS** |
| **M06** Runtime Switch | `schedctl test` | 3 | 2.9s | Rejected `-1, 4, 99`; switched across all 4 policies live under 3-CPU load; online-only `CPU 0..2` util `56.1%` | **PASS** |
| **M07** Perf Analyzer | `ps test` | 1 | 2.1s | CPU child `cpu=11 wait=0 slp=0 turn=11 runs=12`; Sleep child (`pause(10)`) `cpu=0 wait=1 slp=10 turn=11 runs=11` (`cpu+wait+slp == turn`) | **PASS** |
| **M08** Benchmark | `schedbench` | 1 | 12.5s (mixed) | Reproducible across 2 full runs (see Section 4 below) | **PASS** |
| **M09** CPU Limits | `cpulimittest` | 1 | 4.8s | `[RR] limit=8 -> rtime=8 limit_killed=1`; `[FCFS] limit=6 -> rtime=6 limit_killed=1`; sleeper `limit=5` slept `12` ticks and exited `0`; fork inheritance enforced at `rtime=5` | **PASS** |
| **M10** Mem Limits | `memlimittest` | 3 | 1.1s | Rejected `initproc`, `< sz`, `> TRAPFRAME`; enforced eager `sbrk` + shrink/regrow, lazy `sbrklazy`, `malloc`, `exec`, fork inheritance, and sibling isolation | **PASS** |

**Summary:** `10/10` SchedX suites **PASSED** + stock `usertests -q` **PASSED** (0 panics, 0 warnings).

---

## 4. Actual Reproducible `schedbench` Comparison Results (`CPUS=1`, Run 1 / Run 2)

### Workload A: CPU-Bound (2 long + 2 short workers)
| Policy | AvgCPU (R1/R2) | AvgWait (R1/R2) | AvgTurn (R1/R2) | AvgResp (R1/R2) | WorkerSW (R1/R2) | SysUtil% (R1/R2) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `RR(Q=1)` | 6.7 / 5.7 | 14.2 / 12.0 | 21.0 / 17.7 | **1.5 / 1.5** | 31 / 27 | 100.0% / 95.8% |
| `RR(Q=4)` | 6.5 / 5.7 | 14.5 / 12.0 | 21.0 / 17.7 | 5.7 / 5.7 | 9 / 8 | 100.0% / 100.0% |
| `FCFS` | 5.5 / 6.0 | 10.7 / 11.7 | 16.2 / 17.7 | 10.7 / 11.7 | **4 / 4** | 100.0% / 100.0% |
| `PRIO+Age` | 5.5 / 6.0 | **6.0 / 6.0** | **11.5 / 12.0** | 4.7 / 4.7 | 8 / 9 | 100.0% / 100.0% |
| `MLFQ` | 5.5 / 5.7 | 12.7 / 15.2 | 18.2 / 21.0 | **1.5 / 1.5** | 13 / 14 | 100.0% / 100.0% |

### Workload B: IO/Sleep-Bound (4 interactive workers)
All 5 policies converged closely in both runs: `AvgTurn 6.2–6.5`, `AvgWait 0.0–0.2`, `AvgResp 0.0`, `WorkerSW 27–29`, `Elapsed 7 ticks`.

### Workload C: Mixed (2 CPU hogs + 2 interactive workers)
| Policy | AvgCPU (R1/R2) | AvgWait (R1/R2) | AvgTurn (R1/R2) | AvgResp (R1/R2) | WorkerSW (R1/R2) | SysUtil% (R1/R2) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `RR(Q=1)` | 5.2 / 5.5 | 7.2 / 7.7 | 14.0 / 14.7 | **1.2 / 1.2** | 31 / 32 | 100.0% / 100.0% |
| `RR(Q=4)` | 4.5 / 5.0 | 12.2 / 13.0 | 18.7 / 20.0 | 5.0 / 5.0 | 16 / 16 | 90.0% / 90.9% |
| `FCFS` | 4.5 / 4.5 | 11.2 / 11.2 | 18.7 / 18.7 | 11.2 / 11.2 | **16 / 16** | 75.0% / 75.0% |
| `PRIO+Age` | 4.5 / 5.0 | **2.7 / 3.0** | **10.2 / 11.0** | 2.5 / 2.5 | 25 / 26 | 100.0% / 100.0% |
| `MLFQ` | 4.5 / 5.2 | 5.2 / 5.5 | 12.7 / 13.7 | **1.2 / 1.2** | 26 / 26 | 100.0% / 100.0% |
