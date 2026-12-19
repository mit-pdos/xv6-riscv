# SchedX — Complete Command Reference (`COMMAND_REFERENCE.md`)

Every command listed below is verified directly against `Makefile` (`UPROGS`) and `user/*.c` in the final repository. No unimplemented or fictional commands are listed.

---

## 1. Quick Command Table

| Command | Syntax | Purpose | Example | Expected Behavior | Responsible Student |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`schedctl`** | `schedctl [status\|baseline\|rr [q]\|fcfs\|prio [int\|off]\|mlfq [boost]\|test]` | Inspect or switch active scheduling policy & parameters at runtime | `schedctl mlfq 40` | Switches policy safely without rebooting and prints live status + per-CPU utilization | **Ibraheem** (M06) |
| **`ps`** | `ps` or `ps test` | Display live process performance table or run controlled accounting self-test | `ps` | Prints policy header + every active process's PID, state, prio, Q, CPU, wait, sleep, response, turnaround, runs, and size | **Sajid** (M07) |
| **`schedbench`** | `schedbench [cpu\|io\|mixed]` | Run reproducible multi-policy benchmark comparison | `schedbench mixed` | Runs identical worker batches under `RR(Q=1)`, `RR(Q=4)`, `FCFS`, `PRIO+Age`, and `MLFQ` and prints comparison table | **Sajid** (M08) |
| **`priotest`** | `priotest` | Verify Priority-Based CPU Scheduling | `priotest` | Tests bounds, fork inheritance, priority ordering, equal-priority RR tie-breaking, and live promotion; prints `ALL PRIORTEST CHECKS PASSED` | **Huzaifa** (M01) |
| **`agingtest`** | `agingtest` | Verify Dynamic Priority Aging | `agingtest` | Tests aging params, sleeper immunity, `PRIO_MIN` clamping, `base_prio` preservation, and starvation prevention; prints `ALL AGINGTEST CHECKS PASSED` | **Huzaifa** (M02) |
| **`mlfqtest`** | `mlfqtest` | Verify 4-Level MLFQ Scheduling | `mlfqtest` | Tests boost bounds, `Q0->Q3` demotion, `Q3->Q0` periodic boost, interactive vs hog latency, and policy switch; prints `ALL MLFQTEST CHECKS PASSED` | **Haseeb** (M03) |
| **`rrtest`** | `rrtest` | Verify Configurable Round Robin | `rrtest` | Tests quantum bounds, `Q=1/5/15` context-switch scaling, live quantum switching, and early sleep; prints `ALL RRTEST CHECKS PASSED` | **Haseeb** (M04) |
| **`fcfstest`** | `fcfstest` | Verify Non-Preemptive FCFS | `fcfstest` | Tests param rejection, strict serial arrival order (`sw=1` on `CPUS=1`), block/wake tail re-entry, and switching; prints `ALL FCFSTEST CHECKS PASSED` | **Ibraheem** (M05) |
| **`cpulimittest`** | `cpulimittest` | Verify CPU Time Limit Manager | `cpulimittest` | Tests validation, runaway kill under `RR` & `FCFS`, sleeper immunity, unlimited/clear, and fork inheritance; prints `ALL CPULIMITTEST CHECKS PASSED` | **Abu Bakar** (M09) |
| **`memlimittest`** | `memlimittest` | Verify Process Memory Limit Manager | `memlimittest` | Tests validation, eager `sbrk` + shrink/regrow, lazy `sbrklazy`, `malloc` & `exec` caps, fork inheritance, and sibling isolation; prints `ALL MEMLIMITTEST CHECKS PASSED` | **Abu Bakar** (M10) |

---

## 2. Simple-English Explanation of Each Command

### `schedctl` (Scheduler Control Utility)
Think of `schedctl` as the control panel for the SchedX kernel:
- `schedctl` or `schedctl status` — Shows which policy is currently active, the RR quantum, whether aging is on, MLFQ boost interval, uptime ticks, total context switches, and each online CPU's utilization percentage.
- `schedctl baseline` — Switches back to the exact original xv6 behavior (`RR`, quantum = `1`).
- `schedctl rr 4` — Switches to Configurable Round Robin with a 4-tick time slice (`1..100`).
- `schedctl fcfs` — Switches to non-preemptive First Come First Served.
- `schedctl prio 10` — Switches to Priority Scheduling with Dynamic Aging every `10` ticks (`schedctl prio off` disables aging).
- `schedctl mlfq 50` — Switches to 4-level MLFQ with a global priority boost every `50` ticks (`10..1000`).
- `schedctl test` — Automatically tests invalid policy rejection and live switching across all policies while background workers run.

### `ps` (Process Performance Analyzer)
- `ps` — Like Linux `ps`, shows every active process in xv6 along with real kernel measurements: `PID`, `PPID`, `STATE`, `NAME`, `PRIO` (effective priority), `Q` (MLFQ queue `0..3`), `CPU` (`rtime`), `WAIT` (`wtime`), `SLP` (`stime`), `RESP` (response time), `TURN` (turnaround/age), `RUNS` (context switches), and `SZ(KB)`.
- `ps test` — Runs one controlled CPU-bound child and one `pause(10)` sleep-bound child, prints the live table, and mathematically verifies `cpu + wait + slp ≈ turnaround`.

### `schedbench` (Benchmark & Comparison Tool)
- `schedbench` — Runs all 3 workloads (**CPU-Bound**, **IO/Sleep-Bound**, **Mixed**) across all 5 policy modes (`RR(Q=1)`, `RR(Q=4)`, `FCFS`, `PRIO+Age`, `MLFQ`) and prints aligned comparison tables.
- `schedbench cpu`, `schedbench io`, or `schedbench mixed` — Runs just one workload (faster for quick live demos!).

### Verification Commands (`priotest`, `agingtest`, `mlfqtest`, `rrtest`, `fcfstest`, `cpulimittest`, `memlimittest`)
Each test command exercises its module's real kernel system calls, prints observed kernel metrics, automatically restores the default `SCHED_RR (Q=1)` policy when finished, and prints a clear `ALL ... CHECKS PASSED` banner (or `FAIL: <reason>` if anything goes wrong).
