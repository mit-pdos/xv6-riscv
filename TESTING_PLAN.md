# SchedX — Testing & Validation Plan (`TESTING_PLAN.md`)

> **Status:** Design Specification (Pre-Implementation — Awaiting Approval)

---

## 1. Test Environments & Execution Modes

| Mode | Command | Purpose |
| :--- | :--- | :--- |
| **Baseline Regression (SMP)** | `./test-xv6.py -q usertests` | Verifies stock xv6 compatibility (fork, exec, lazy/eager sbrk, pipes, FS, traps) under default `SCHED_RR (Q=1)` on `CPUS=3`. |
| **Deterministic Policy Verification** | `make CPUS=1 qemu` | Verifies strict serial ordering for FCFS, Priority, Aging, MLFQ demotion/boost, and RR quantum scaling without multi-core parallelism masking ordering. |
| **SMP Concurrency & Stress** | `make CPUS=3 qemu` | Verifies absence of spinlock panics (`acquire`, `release`, `sched locks`), lost wakeups, or deadlocks under live policy switching and concurrent workloads. |

---

## 2. Module-by-Module Functional Test Cases

### M06 — Runtime Scheduling Policy Selection
- **T6.1 Boot Default:** Boot kernel; run `schedctl status`; assert `policy == SCHED_RR`, `rr_quantum == 1`, `aging_enabled == 1`.
- **T6.2 Invalid Inputs:** Call `setsched(-1, 0)`, `setsched(99, 0)`, `setsched(SCHED_RR, -5)`, `setsched(SCHED_RR, 999)`; assert all return `-1` and leave active policy unchanged.
- **T6.3 Live Switch Preservation:** Start 4 background CPU/IO jobs; switch `RR -> FCFS -> PRIORITY -> MLFQ -> RR` every 5 ticks; verify no kernel panic and verify `rtime`/`wtime`/`stime` increase monotonically (never reset to `0`).

### M04 — Configurable Round Robin Scheduling
- **T4.1 Quantum Scaling (`CPUS=1`):** Run 3 identical CPU-bound children with `Q = 1`, `Q = 5`, `Q = 20`. Assert:
  - Total `ctx_switches` strictly decreases as `Q` increases (`switches(1) > switches(5) > switches(20)`).
  - All 3 children receive nearly equal `rtime` (within ±15%).

### M05 — First Come First Served Scheduling
- **T5.1 Non-Preemptive Serial Order (`CPUS=1`):** Switch to `SCHED_FCFS`. Fork 3 CPU-bound children A, B, C spaced by 1 tick (`pause(1)` between forks). Assert:
  - `A.etime <= B.first_run_tick` (or A completes before B accumulates CPU) and `B.etime <= C.first_run_tick`.
  - Context switches per CPU-bound job remain minimal (no timer-driven interleaving).
- **T5.2 Voluntary Sleep Handoff (`CPUS=1`):** Fork Job A (calls `pause(10)` then CPU work) and Job B (immediate CPU work). Assert Job B runs immediately while A sleeps rather than stalling the CPU.

### M01 & M02 — Priority-Based Scheduling & Dynamic Priority Aging
- **T1.1 Strict Priority Order (`CPUS=1`, aging disabled via `setsched(SCHED_PRIORITY, -1)`):** Fork 3 CPU-bound jobs with priorities `2` (high), `15` (med), `28` (low). Assert completion order: High -> Med -> Low.
- **T1.2 Bounds & Inheritance:** Assert `setpriority(0, -1)` and `setpriority(0, 32)` return `-1`; set parent priority to `7`, fork child, assert `getpriority(child) == 7`.
- **T2.1 Starvation Prevention (`CPUS=1`, aging enabled with `interval = 5`):** Start 1 low-priority (`30`) job alongside continuous high-priority (`2`) jobs. Assert that with aging disabled the low-priority job gets `0` ticks, and with aging enabled its `eff_prio` boosts and it makes measurable progress and completes.

### M03 — Multilevel Feedback Queue Scheduling
- **T3.1 CPU Hog Demotion (`CPUS=1`):** Run a long CPU-bound job under `SCHED_MLFQ`; poll `getprocinfo()` and assert `mlfq_level` progresses `0 -> 1 -> 2 -> 3`.
- **T3.2 Interactive Responsiveness (`CPUS=1`):** Run 2 CPU hogs (`Q3`) alongside 1 interactive job (`pause(2)` + tiny CPU burst). Assert the interactive job has dramatically lower `response_time` and `wtime` than the CPU hogs.
- **T3.3 Anti-Gaming Check:** Run a job that repeatedly burns slightly less than 1 tick and sleeps; verify cumulative `mlfq_level_ticks` eventually demotes it rather than letting it camp in `Q0` forever.
- **T3.4 Periodic Priority Boost:** Wait `> mlfq_boost_ticks` (e.g., 60 ticks) while `Q3` jobs are active; observe via `ps`/`getprocinfo` that jobs are lifted back to `Q0`.

### M07 — Process Performance Analyzer
- **T7.1 Accounting Identity:** For a process that burns CPU and calls `pause(10)`, verify via `waitx()`:
  - `turnaround = etime - ctime >= 10`
  - `response = first_run_tick - ctime >= 0`
  - `rtime + wtime + stime` matches `turnaround` within `±2` ticks (boundary rounding).
- **T7.2 `ps` & `getschedstats` Sanity:** Run `ps` and `schedctl status`; verify PID 1 (`init`) and `sh` appear with valid states, non-zero `sz`, and `0 <= cpu_util <= 100.0%`.

### M09 — CPU Time Limit Manager
- **T9.1 Enforcement Under RR & FCFS:** Fork an infinite-loop child, call `setcpulimit(child_pid, 10)`, and wait via `waitx()`. Assert child terminates with `limit_killed == 1` and `rtime` in `[10, 11]` — **both under `SCHED_RR` and under `SCHED_FCFS`**.
- **T9.2 Unlimited & Protection:** Assert `setcpulimit(1, 5)` (on `init`) returns `-1`. Assert `setcpulimit(pid, 0)` clears a previously set limit.

### M10 — Process Memory Limit Manager
- **T10.1 Eager `sbrk` Enforcement:** Set `mem_limit = current_sz + 16384` (4 pages). Assert `sbrk(8192)` succeeds and a subsequent `sbrk(16384)` returns `SBRK_ERROR` (`(char *)-1`).
- **T10.2 Lazy `sbrklazy` Enforcement:** Set `mem_limit = current_sz + 16384`. Assert `sbrklazy(32768)` returns `SBRK_ERROR`.
- **T10.3 `malloc` Enforcement:** Set a tight `mem_limit` (< 64 KB headroom); assert `malloc(4096)` returns `0` cleanly without panicking the kernel.
- **T10.4 Shrink & Regrow:** Call `sbrk(-8192)` after hitting limit, then assert `sbrk(8192)` succeeds again.
- **T10.5 `exec` Enforcement:** Set `mem_limit` smaller than a target binary's ELF+stack size; assert `exec()` returns `-1` and caller survives intact.

### M08 — Scheduling Benchmark & Comparison Tool (`schedbench`)
- **T8.1 End-to-End Comparison:** Run `schedbench` across all 4 policies (`RR Q=1`, `RR Q=4`, `FCFS`, `PRIORITY+Aging`, `MLFQ`) on:
  1. Pure CPU-bound workload (5 jobs)
  2. Pure I/O-bound workload (5 jobs with `pause`)
  3. Mixed workload (3 CPU hogs + 3 interactive jobs)
- Verify `schedbench` prints formatted tables of Avg Wait, Avg Turnaround, Avg Response, Context Switches, and CPU Utilization without crashing or overflowing the user stack.

---

## 3. Acceptance Criteria (Definition of Done)

1. `make clean && make kernel/kernel fs.img` compiles with **zero warnings** under `-Wall -Werror`.
2. `./test-xv6.py -q usertests` passes 100% under default `SCHED_RR (Q=1)`.
3. All test cases `T1.1` through `T10.5` pass on `CPUS=1` and stability tests pass on `CPUS=3`.
4. No `panic:` messages (`sched locks`, `acquire`, `release`, `kfree`, `freewalk`) occur under 60-second SMP stress runs.
