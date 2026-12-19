# SchedX — 5-Student Module Assignment & Contribution Guide (`MODULE_ASSIGNMENT.md`)

This document explains each BS Computer Science student's exact responsibilities, source files, system connections, demo commands, and how to explain their work clearly to the teacher.

---

## 1. Team Allocation Overview

| Student | Assigned Modules | Primary Kernel/User Files | Demo Commands |
| :--- | :--- | :--- | :--- |
| **Huzaifa** | **M01** Priority-Based CPU Scheduling<br>**M02** Dynamic Priority Aging | `kernel/schedx.c` (`pick_priority`, `has_higher_prio_runnable`, `schedx_set_priority`, `schedx_get_priority`, aging in `schedx_tick`), `kernel/trap.c` (`clockintr` order), `user/priotest.c`, `user/agingtest.c` | `priotest`, `agingtest`, `schedctl prio 5` |
| **Haseeb** | **M03** Multilevel Feedback Queue (MLFQ)<br>**M04** Configurable Round Robin (RR) | `kernel/schedx.c` (`pick_mlfq`, `has_higher_mlfq_runnable`, `pick_rr`, MLFQ demotion & boost), `user/mlfqtest.c`, `user/rrtest.c` | `mlfqtest`, `rrtest`, `schedctl mlfq 40`, `schedctl rr 4` |
| **Ibraheem** | **M05** First Come First Served (FCFS)<br>**M06** Runtime Scheduling Policy Selection | `kernel/schedx.h`, `kernel/schedx.c` (`schedx_init`, `pick_fcfs`, `schedx_pick_next`, `schedx_set_policy`), `kernel/proc.c` (`scheduler`), `user/fcfstest.c`, `user/schedctl.c` | `fcfstest`, `schedctl`, `schedctl test` |
| **Sajid** | **M07** Process Performance Analyzer<br>**M08** Scheduling Benchmark & Comparison Tool | `kernel/proc.h`, `kernel/proc.c` (`kwaitx`), `kernel/schedx.c` (`schedx_tick` accounting, `schedx_get_procinfo`, `schedx_get_stats`), `user/ps.c`, `user/schedbench.c` | `ps`, `ps test`, `schedbench` |
| **Abu Bakar** | **M09** CPU Time Limit Manager<br>**M10** Process Memory Limit Manager | `kernel/schedx.c` (`schedx_set_cpu_limit`, `schedx_set_mem_limit`, `schedx_check_mem_limit`, CPU limit in `schedx_tick`), `kernel/proc.c` (`growproc`, `kfork`), `kernel/sysproc.c` (`sys_sbrk`), `kernel/vm.c` (`vmfault`), `kernel/exec.c` (`kexec`), `user/cpulimittest.c`, `user/memlimittest.c` | `cpulimittest`, `memlimittest` |

---

## 2. Module Dependency Graph

```mermaid
flowchart TD
    subgraph Shared["Shared Kernel Core (Ibraheem + Sajid)"]
        SH["kernel/schedx.h"]
        SC["kernel/schedx.c (Unified Dispatcher)"]
        PROC["kernel/proc.h & proc.c"]
        TRAP["kernel/trap.c"]
    end

    M06["Ibraheem: M06 Runtime Policy Selection"]
    M05["Ibraheem: M05 FCFS"]
    M01["Huzaifa: M01 Priority Scheduling"]
    M02["Huzaifa: M02 Dynamic Priority Aging"]
    M03["Haseeb: M03 MLFQ"]
    M04["Haseeb: M04 Configurable RR"]
    M07["Sajid: M07 Process Performance Analyzer"]
    M08["Sajid: M08 Benchmark & Comparison"]
    M09["Abu Bakar: M09 CPU Time Limit Manager"]
    M10["Abu Bakar: M10 Process Memory Limit Manager"]

    SH --> SC
    SC --> PROC
    SC --> TRAP

    M06 --> SC
    M05 --> M06
    M01 --> M06
    M02 --> M01
    M02 --> M07
    M03 --> M06
    M03 --> M07
    M04 --> M06
    M07 --> PROC
    M07 --> TRAP
    M09 --> M07
    M10 --> PROC
    M08 --> M01
    M08 --> M02
    M08 --> M03
    M08 --> M04
    M08 --> M05
    M08 --> M06
    M08 --> M07
```

---

## 3. Individual Student Guides

### 1. Huzaifa — Priority-Based CPU Scheduling (M01) & Dynamic Priority Aging (M02)
- **What you developed (in simple words):** You gave every xv6 process a priority number from `0` (most urgent) to `31` (least urgent), with default `15`. When Priority mode is active, the CPU always chooses the runnable process with the lowest priority number. Because high-priority jobs could starve low-priority jobs forever, you also built **Dynamic Priority Aging**, which gradually boosts the effective priority (`eff_prio`) of any waiting `RUNNABLE` process every `aging_interval` ticks, then resets `eff_prio` back to `base_prio` once it runs.
- **Files you worked on:** `kernel/schedx.c` (`pick_priority`, `has_higher_prio_runnable`, `schedx_set_priority`, `schedx_get_priority`, aging in `schedx_tick`), `kernel/trap.c` (calling `schedx_tick()` before `wakeup(&ticks)` so sleeping processes are never falsely aged), `kernel/sysproc.c` (`sys_setpriority`, `sys_getpriority`), `user/priotest.c`, `user/agingtest.c`.
- **How your modules connect:** Uses Ibraheem's unified dispatcher (`schedx_pick_next` / `setsched`) and Sajid's `waitx`/`getprocinfo` for verification; never interferes with Haseeb's MLFQ because aging only runs when `policy == SCHED_PRIORITY`.
- **Commands to demo:** `priotest`, `agingtest`, `schedctl prio 5`.
- **How to explain to your teacher:** *"Stock xv6 treats every process equally. I added real kernel priority scheduling (`0..31`) with round-robin tie-breaking and fork inheritance. To solve priority starvation, I added Dynamic Priority Aging that boosts only genuinely waiting `RUNNABLE` processes—never sleeping ones—while keeping their original `base_prio` intact."*

### 2. Haseeb — Multilevel Feedback Queue (M03) & Configurable Round Robin (M04)
- **What you developed (in simple words):**
  - **MLFQ (M03):** You created 4 automatic priority levels (`Q0` highest to `Q3` lowest) with growing time slices (`1, 2, 4, 8` ticks). Every new process starts in `Q0`. Interactive jobs that sleep quickly stay in `Q0`/`Q1` and feel fast, while heavy CPU hogs automatically get demoted down to `Q3`. Every `mlfq_boost_ticks` (default `50`), all processes are boosted back to `Q0` to prevent starvation. You also prevented "sleep gaming" by tracking cumulative ticks per level (`mlfq_level_ticks`).
  - **Configurable RR (M04):** You upgraded xv6's hardcoded 1-tick Round Robin so the user can configure any time quantum from `1` to `100` ticks at runtime using a circular `rr_cursor` for fair rotation.
- **Files you worked on:** `kernel/schedx.c` (`pick_mlfq`, `has_higher_mlfq_runnable`, `pick_rr`, `schedx_on_timer_tick`, `schedx_should_preempt`, periodic boost in `schedx_tick`), `user/mlfqtest.c`, `user/rrtest.c`.
- **How your modules connect:** Plugs into Ibraheem's unified framework (`schedx_pick_next`, `setsched`), relies on Sajid's `getprocinfo`/`waitx` to display `mlfq_level` and context switches, and keeps `RR(Q=1)` as the exact xv6 boot baseline.
- **Commands to demo:** `mlfqtest`, `rrtest`, `schedctl mlfq 40`, `schedctl rr 4`.
- **How to explain to your teacher:** *"Priority scheduling requires users to know priorities in advance. My 4-level MLFQ learns process behavior automatically—demoting CPU hogs and keeping interactive jobs responsive—with periodic boosts to prevent starvation and cumulative tick tracking to prevent gaming. I also made Round Robin's time quantum configurable at runtime from 1 to 100 ticks."*

### 3. Ibraheem — First Come First Served (M05) & Runtime Policy Selection (M06)
- **What you developed (in simple words):**
  - **Runtime Policy Selection (M06):** You designed the shared scheduler framework (`schedx_pick_next`, `schedx_should_preempt`, `schedx_set_policy`) and `schedctl` CLI so the user can switch live between `RR (baseline)`, `RR (configurable)`, `FCFS`, `PRIORITY`, and `MLFQ` without rebooting, using release-acquire atomic publication so multiple CPUs never see half-updated settings, and **without resetting historical performance counters**.
  - **FCFS (M05):** You implemented true non-preemptive First Come First Served ordered by a strictly increasing 64-bit arrival sequence (`p->seq`). Running processes are not preempted by timer ticks—they keep the CPU until they sleep, exit, or are killed—while timer interrupts remain enabled so accounting, `kill`, and Abu Bakar's CPU limits still work safely.
- **Files you worked on:** `kernel/schedx.h`, `kernel/schedx.c` (`schedx_init`, `pick_fcfs`, `schedx_pick_next`, `schedx_set_policy`, `schedx_on_wakeup`), `kernel/proc.c` (`scheduler`), `kernel/main.c`, `user/fcfstest.c`, `user/schedctl.c`.
- **How your modules connect:** Your unified framework is the backbone that Huzaifa's and Haseeb's policies plug into, Sajid's `schedbench` switches through, and Abu Bakar's CPU limit safely interrupts even during non-preemptive FCFS.
- **Commands to demo:** `schedctl status`, `fcfstest`, `schedctl test`.
- **How to explain to your teacher:** *"Instead of recompiling the kernel for every scheduling algorithm, I built one unified, lock-safe dispatcher with atomic live policy switching (`schedctl`). I also implemented true non-preemptive FCFS using monotonic arrival sequence numbers—not fake round-robin—while keeping timer interrupts alive for safety and accounting."*

### 4. Sajid — Process Performance Analyzer (M07) & Benchmark & Comparison Tool (M08)
- **What you developed (in simple words):**
  - **Process Performance Analyzer (M07):** You added real kernel-level timing counters to `struct proc` (`ctime`, `first_run_tick`, `etime`, `rtime`, `wtime`, `stime`, `ctx_switches`) and per-CPU online `busy_ticks`/`idle_ticks`. You added `waitx()`, `getprocinfo()`, and `getschedstats()` syscalls, and built the `ps` user tool showing live process tables and controlled workload checks.
  - **Benchmark Tool (M08):** You built `schedbench`, which runs identical CPU-bound, I/O-bound, and Mixed workloads across all 5 policy modes (`RR(Q=1)`, `RR(Q=4)`, `FCFS`, `PRIO+Age`, `MLFQ`) and prints a side-by-side comparison table using integer fixed-point math.
- **Files you worked on:** `kernel/proc.h`, `kernel/proc.c` (`kwaitx`, lifecycle hooks), `kernel/schedx.c` (`schedx_tick` accounting, `schedx_get_procinfo`, `schedx_get_stats`, `schedx_cpu_online`), `kernel/sysproc.c`, `user/ps.c`, `user/schedbench.c`.
- **How your modules connect:** Every other student's tests rely on your `waitx()` and `getprocinfo()` syscalls to prove their kernel behavior with real numbers; Abu Bakar's CPU limit directly reads your `p->rtime` counter.
- **Commands to demo:** `ps`, `ps test`, `schedbench mixed` (or full `schedbench`).
- **How to explain to your teacher:** *"You cannot improve scheduling if you cannot measure it. I instrumented the xv6 kernel to measure exact running, waiting, sleeping, response, turnaround, dispatch counts, and online-CPU utilization per tick, exposed them via `waitx`/`getprocinfo`/`getschedstats`, and built `ps` and `schedbench` to compare all policies fairly on identical workloads."*

### 5. Abu Bakar — CPU Time Limit Manager (M09) & Process Memory Limit Manager (M10)
- **What you developed (in simple words):**
  - **CPU Time Limit Manager (M09):** You added `setcpulimit(pid, max_ticks)` so a process is automatically terminated if its real CPU execution time (`rtime`) reaches `max_ticks`. Termination sets `p->killed = 1` safely under `p->lock` and exits cleanly in `usertrap()`, so it never corrupts locks or the scheduler—and it stops infinite loops even under non-preemptive FCFS. Sleeping does not burn CPU budget.
  - **Process Memory Limit Manager (M10):** You added `setmemlimit(pid, max_bytes)` capping user virtual address-space size `p->sz`. You enforced it across **all five** real kernel memory paths: eager `sbrk()` (`growproc`), lazy `sbrklazy()` (`sys_sbrk`), demand page faults (`vmfault`), `exec()` (`kexec`), and `fork()` (`kfork`), using a lock-free atomic check so it never deadlocks inside `copyout()`.
- **Files you worked on:** `kernel/schedx.c` (`schedx_set_cpu_limit`, `schedx_set_mem_limit`, `schedx_check_mem_limit`, enforcement in `schedx_tick`), `kernel/proc.c` (`growproc`, `kfork`), `kernel/sysproc.c` (`sys_sbrk`, `sys_setcpulimit`, `sys_setmemlimit`), `kernel/vm.c` (`vmfault`), `kernel/exec.c` (`kexec`), `user/cpulimittest.c`, `user/memlimittest.c`.
- **How your modules connect:** Uses Sajid's `p->rtime` counter for CPU enforcement, protects Ibraheem's non-preemptive FCFS from runaway infinite loops, and cleanly isolates limited processes so unlimited processes (and `initproc`) are unaffected.
- **Commands to demo:** `cpulimittest`, `memlimittest`.
- **How to explain to your teacher:** *"A real OS must stop one misbehaving process from hogging the CPU or RAM. I added kernel-enforced per-process CPU tick budgets and memory byte caps. Both are inherited on `fork()`, protect `init` (PID 1), and enforce limits on every real allocation path—including modern xv6's lazy `sbrklazy` and `vmfault` demand paging."*
