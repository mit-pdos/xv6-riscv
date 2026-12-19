# SchedX — Project Specification (`PROJECT_SPEC.md`)

> **Status:** Design Specification (Pre-Implementation — Awaiting Approval)  
> **Target Baseline:** Modern upstream `xv6-RISC-V` (`kernel/proc.c`, `kernel/trap.c`, `kernel/vm.c`, `kernel/sysproc.c`, `kernel/exec.c`)

---

## 1. Project Overview

**SchedX** is an extensible process scheduling, performance analysis, and resource-management subsystem for **xv6-RISC-V**. It replaces xv6's hardcoded 1-tick table-scan round-robin loop with a unified, runtime-configurable scheduler framework while preserving 100% compatibility with stock xv6's process model, locking invariants, lazy/eager virtual memory paths, and baseline `usertests`.

### 1.1 Design Goals
1. **Preserve xv6 Baseline:** At boot, SchedX defaults to `SCHED_RR` with `rr_quantum = 1`, `cpu_limit = 0` (unlimited), and `mem_limit = 0` (unlimited), matching original xv6 behavior.
2. **Unified Runtime-Switchable Scheduler:** A single `scheduler()` loop dispatches across all supported policies (`RR`, `FCFS`, `PRIORITY`, `MLFQ`) via a common policy interface without kernel recompilation.
3. **Accurate Observability:** Track creation, first-run (response), running (CPU), ready (waiting), sleeping, exit (turnaround), context-switch, and per-CPU busy/idle ticks without resetting historical metrics on policy changes.
4. **Enforceable Resource Governance:** Enforce per-process CPU tick caps and virtual/physical memory caps across all actual allocation and execution paths (`sys_sbrk` eager & lazy, `growproc`, `vmfault`, `kexec`, `kfork`).
5. **Honest Multicore Semantics:** Explicitly distinguish deterministic single-core (`CPUS=1`) scheduling guarantees from multiprocessor (`CPUS=3`) concurrent execution behavior.

---

## 2. Official Ten Project Modules

| ID | Module Name | Layer | Primary Responsibility |
| :--- | :--- | :--- | :--- |
| **M01** | **Priority-Based CPU Scheduling** | Kernel + User | Static/dynamic priority levels (`0..31`), highest-priority dispatch, fork inheritance, `setpriority`/`getpriority`. |
| **M02** | **Dynamic Priority Aging** | Kernel (+ Config) | Prevents starvation under `SCHED_PRIORITY` by boosting `eff_prio` of waiting `RUNNABLE` processes every `aging_interval` ticks and resetting upon dispatch. |
| **M03** | **Multilevel Feedback Queue Scheduling** | Kernel + User | 4-level feedback queue (`Q0..Q3`) with quanta `{1, 2, 4, 8}`, demotion on quantum exhaustion, anti-gaming cumulative level ticks, and periodic priority boost. |
| **M04** | **Configurable Round Robin Scheduling** | Kernel + User | Runtime-configurable time quantum (`1..100` ticks, default `1`), per-process slice tracking, rotating cursor fairness. |
| **M05** | **First Come First Served Scheduling** | Kernel + User | Strict arrival-order dispatch `(ctime, seq)` with non-preemptive timer semantics (timer interrupts stay active for accounting/kill/CPU limits). |
| **M06** | **Runtime Scheduling Policy Selection** | Kernel + User | Shared scheduler framework, atomic/locked policy configuration (`setsched`), safe live switching without resetting historical metrics, `schedctl` CLI. |
| **M07** | **Process Performance Analyzer** | Kernel + User | Per-process & per-CPU tick accounting, `waitx`, `getprocinfo`, `getschedstats`, and `ps` / `pstat` monitoring utility. |
| **M08** | **Scheduling Benchmark and Comparison Tool** | User | Reproducible workload generator (`schedbench`) comparing `RR`, `FCFS`, `PRIORITY`, and `MLFQ` on CPU-bound, I/O-bound, mixed, and starvation workloads. |
| **M09** | **CPU Time Limit Manager** | Kernel + User | Per-process CPU tick cap (`cpu_limit`, default `0` = unlimited), `setcpulimit`, safe termination via `killed` flag when `rtime >= cpu_limit`. |
| **M10** | **Process Memory Limit Manager** | Kernel + User | Per-process memory cap (`mem_limit`, default `0` = unlimited), `setmemlimit`, enforcement across `sys_sbrk` (eager & lazy), `growproc`, `vmfault`, `kexec`, and `kfork`. |

---

## 3. Shared Policy & Configuration Parameters

All constants below are proposed to live in a new shared header `kernel/schedx.h` (included by both kernel and user programs).

### 3.1 Scheduling Policy Identifiers (Proposed)
| Identifier | Value | Description |
| :--- | :---: | :--- |
| `SCHED_RR` | `0` | Configurable Round Robin (**boot default**) |
| `SCHED_FCFS` | `1` | Non-Preemptive First Come First Served |
| `SCHED_PRIORITY` | `2` | Priority-Based Scheduling (with optional Dynamic Priority Aging) |
| `SCHED_MLFQ` | `3` | 4-Level Multilevel Feedback Queue |

### 3.2 Safe Defaults & Bounds (Proposed)
| Parameter | Default | Allowed Range | Notes |
| :--- | :---: | :---: | :--- |
| Active Policy | `SCHED_RR` (`0`) | `0..3` | Preserves stock xv6 on boot |
| `rr_quantum` | `1` tick | `1..100` ticks | `1` tick = exact stock xv6 RR |
| `base_prio` / `eff_prio` | `15` | `0` (highest) .. `31` (lowest) | Lower numeric value = higher priority |
| `aging_enabled` | `1` (enabled) | `0` or `1` | Active only under `SCHED_PRIORITY` |
| `aging_interval` | `10` ticks | `1..1000` ticks | Boosts `eff_prio` by `1` toward `0` per interval |
| `MLFQ_LEVELS` | `4` | Fixed `0..3` | `Q0` highest, `Q3` lowest |
| `mlfq_quanta[4]` | `{1, 2, 4, 8}` | Positive ticks | Per-level time slice before demotion |
| `mlfq_boost_ticks` | `50` ticks | `10..1000` ticks | Global boost of all active procs to `Q0` |
| `cpu_limit` | `0` (unlimited) | `0` or `>= 1` ticks | Cannot kill `initproc` (PID 1) |
| `mem_limit` | `0` (unlimited) | `0` or `>= p->sz` bytes | Checked against virtual size `sz` & lazy `vmfault` |

---

## 4. Benchmark Data Structures (Proposed — M08)

To ensure `user/schedbench.c` produces consistent, machine-comparable tables across all four policies, it will use these proposed user-space structures:

```c
// Proposed user-space benchmark structures (user/schedbench.c)
struct bench_job_result {
  int pid;
  int job_type;           // 0 = CPU-bound, 1 = IO-bound, 2 = Mixed
  int initial_prio;
  uint ctime;
  uint first_run_tick;
  uint etime;
  uint rtime;
  uint wtime;
  uint stime;
  uint ctx_switches;
  uint turnaround;        // etime - ctime
  uint response;          // first_run_tick - ctime
  int limit_killed;       // 0 = normal, 1 = CPU limit
};

struct bench_summary {
  int policy;
  int param;              // quantum or aging interval
  int num_jobs;
  uint elapsed_ticks;
  uint total_rtime;
  uint total_wtime;
  uint total_turnaround;
  uint total_response;
  uint total_ctx_switches;
  uint cpu_util_x10;      // integer fixed-point: e.g. 945 => 94.5%
};
```

> **Note on Floating-Point Formatting:** Stock xv6 `user/printf.c` does not implement `%f`. All averages and CPU utilization percentages MUST be computed and printed using integer fixed-point arithmetic (e.g., `x10` printed as `%d.%d`).

---

## 5. Non-Goals & Multicore Honesty

- **No floating-point kernel math:** All accounting and policy logic uses integer arithmetic.
- **No per-CPU run-queue migration engine:** With `NPROC = 64`, scanning `proc[]` is $O(64)$ (~1–2 µs), avoiding complex cross-CPU load balancing bugs while keeping xv6's existing `proc[]` architecture intact.
- **Multicore behavior (`CPUS=3` vs `CPUS=1`):** Strict serial ordering (FCFS completing Job A before Job B starts, or strict single-slot Priority/MLFQ ordering) is mathematically guaranteed only on `CPUS=1`. On `CPUS=3`, up to 3 highest-ranking `RUNNABLE` processes run concurrently on the 3 harts. All concurrency/locking safety guarantees apply to both `CPUS=1` and `CPUS=3`.
