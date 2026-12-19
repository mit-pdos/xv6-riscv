# SchedX — Final University Project Report (`PROJECT_REPORT.md`)

**Project Title:** SchedX — Advanced Process Scheduling and Resource Management System for xv6-RISC-V  
**Team:** Huzaifa, Haseeb, Ibraheem, Sajid, Abu Bakar (BS Computer Science)  
**Platform:** MIT xv6-RISC-V on QEMU (`qemu-system-riscv64`) / WSL2 Ubuntu 24.04

---

## 1. Project Introduction

### 1.1 Background Concepts (In Simple English)
- **What is xv6?** xv6 is MIT's open-source teaching operating system modeled on Unix Version 6, written in ANSI C for modern 64-bit RISC-V multiprocessor systems.
- **What is a process?** A process is a running instance of a program. Inside xv6, each process is represented by a `struct proc` in `kernel/proc.h`, holding its process ID (`pid`), state (`UNUSED`, `USED`, `SLEEPING`, `RUNNABLE`, `RUNNING`, `ZOMBIE`), page table (`pagetable`), memory size (`sz`), kernel stack, trapframe, and open files.
- **What is CPU scheduling?** When more processes are `RUNNABLE` than there are CPU cores, the OS scheduler decides **which process runs next** and **when to preempt it**.
- **Problems with original xv6 scheduling:** Stock xv6's `scheduler()` simply loops over `proc[0..63]` and runs each `RUNNABLE` process for exactly 1 timer tick (~0.1s). It cannot prioritize urgent tasks, cannot prevent starvation under priorities, cannot distinguish interactive tasks from CPU hogs, cannot tune time slices, cannot measure process latency/utilization, and cannot stop a single runaway process from consuming 100% of CPU or RAM.
- **What SchedX adds:** A unified, runtime-switchable kernel scheduling framework supporting **4 scheduling policies** (`RR`, `FCFS`, `PRIORITY` + Dynamic Aging, `MLFQ`), **real kernel-level process & CPU performance accounting**, a **reproducible multi-policy benchmark suite**, and **kernel-enforced CPU & memory resource limits**—all while preserving 100% compatibility with stock xv6 (`./test-xv6.py -q usertests`).

---

## 2. System Architecture

```mermaid
flowchart TB
    subgraph User["User-Space Tools (user/)"]
        U1["schedctl (Ibraheem)"]
        U2["ps & schedbench (Sajid)"]
        U3["priotest / agingtest (Huzaifa)<br/>mlfqtest / rrtest (Haseeb)<br/>fcfstest (Ibraheem)<br/>cpulimittest / memlimittest (Abu Bakar)"]
    end

    subgraph Syscall["System Call Boundary (23..30)"]
        SC["setsched | getschedstats | setpriority | getpriority<br/>waitx | getprocinfo | setcpulimit | setmemlimit"]
    end

    subgraph Kernel["SchedX Unified Kernel Framework (kernel/schedx.c)"]
        PICK["schedx_pick_next()<br/>RR | FCFS | PRIORITY | MLFQ"]
        PRE["schedx_should_preempt()<br/>Timer Preemption Rules"]
        TICK["schedx_tick() (Hart 0)<br/>Accounting | Aging | MLFQ Boost | CPU Limit"]
        MEM["schedx_check_mem_limit()<br/>Lock-Free Atomic Check"]
    end

    subgraph Base["Original xv6 Kernel"]
        P["proc.c: scheduler(), kfork(), kexit(), kwaitx(), sleep(), wakeup(), growproc()"]
        T["trap.c: clockintr(), usertrap(), kerneltrap()"]
        V["vm.c: vmfault() | exec.c: kexec() | sysproc.c: sys_sbrk()"]
    end

    User --> Syscall --> Kernel
    P --> PICK
    T --> PRE
    T --> TICK
    V --> MEM
    P --> MEM
```

---

## 3. Detailed Explanation of All Ten Modules

### M01 — Priority-Based CPU Scheduling (Student: Huzaifa)
- **Problem Solved:** Stock xv6 gives urgent tasks the exact same CPU share as low-importance background tasks.
- **Internal Algorithm:** Each process has `base_prio` and `eff_prio` in `[0..31]` (`0` = highest, `31` = lowest, default `15`). `pick_priority()` scans `proc[]` circularly from `(c->rr_cursor + 1) % NPROC` using single-lock scan + lock-verify and picks the `RUNNABLE` process with the lowest `eff_prio`. Equal priorities break ties via circular RR; `schedx_should_preempt()` yields on timer tick if a strictly higher-priority process is `RUNNABLE` (`has_higher_prio_runnable`) or when `slice_ticks >= rr_quantum`.
- **Files & Syscalls:** `kernel/schedx.c`, `kernel/sysproc.c` — `setpriority(pid, prio)`, `getpriority(pid)`.
- **Command & Test:** `priotest` (`CPUS=1`: High `prio=2` finished at `etime=7`, Med `prio=15` at `etime=9`, Low `prio=28` at `etime=12`).

### M02 — Dynamic Priority Aging (Student: Huzaifa)
- **Problem Solved:** Under strict priority scheduling, continuous high-priority tasks can starve low-priority tasks indefinitely.
- **Internal Algorithm:** Runs inside hart-0 `schedx_tick()` **only when `policy == SCHED_PRIORITY && aging_enabled`**. For every `RUNNABLE` process, `wait_since_run` increments (with overflow guard). When `wait_since_run >= aging_interval`, it resets to `0` and decrements `eff_prio` by `1` (clamped at `PRIO_MIN = 0`). On dispatch, `eff_prio` resets to `base_prio`. Calling `schedx_tick()` **before** `wakeup(&ticks)` in `clockintr()` ensures `SLEEPING` processes in `pause()` are never falsely aged.
- **Files & Syscalls:** `kernel/schedx.c`, `kernel/trap.c` — `setsched(SCHED_PRIORITY, interval|-1|0)`.
- **Command & Test:** `agingtest` (`CPUS=1`: `base=14` boosted to `eff=9` after 5 wait ticks and completed alongside `prio=4` hog; sleeping `base=25` stayed `25`).

### M03 — Multilevel Feedback Queue Scheduling (Student: Haseeb)
- **Problem Solved:** Priority scheduling requires manual priority assignment; users often do not know in advance whether a job is interactive or CPU-bound.
- **Internal Algorithm:** 4 priority queues (`Q0` highest .. `Q3` lowest) with quanta `{1, 2, 4, 8}` ticks. New processes start at `Q0`. `pick_mlfq()` chooses the smallest `mlfq_level`, breaking ties by earliest `mlfq_seq`. When cumulative `mlfq_level_ticks >= mlfq_quanta[level]`, the process demotes to `min(level + 1, 3)` and resets `mlfq_level_ticks = 0`. Voluntary `sleep()` preserves `mlfq_level_ticks` (anti-gaming). Every `mlfq_boost_ticks` (default `50`), all active processes boost back to `Q0` (setting `mlfq_level_ticks = -1` for a currently `RUNNING` process so the pre-boost tick does not instantly re-demote it).
- **Files & Syscalls:** `kernel/schedx.c` — `setsched(SCHED_MLFQ, boost_ticks)`.
- **Command & Test:** `mlfqtest` (`CPUS=1`: CPU hog reached `max_level=3` and boosted back to `Q0`; interactive job had `wtime=0`).

### M04 — Configurable Round Robin Scheduling (Student: Haseeb)
- **Problem Solved:** Stock xv6's fixed 1-tick slice causes excessive context switching for batch workloads and cannot be tuned.
- **Internal Algorithm:** Keeps hardware timer frequency fixed, tracks `p->slice_ticks` per hart in `schedx_on_timer_tick()`, and preempts in `schedx_should_preempt()` only when `slice_ticks >= rr_quantum` (`1..100`, default `1`). `pick_rr()` rotates circularly using `c->rr_cursor`.
- **Files & Syscalls:** `kernel/schedx.c`, `kernel/trap.c` — `setsched(SCHED_RR, quantum)`.
- **Command & Test:** `rrtest` (`CPUS=1`: total context switches scaled cleanly `29 -> 6 -> 3` across `Q=1, 5, 15`).

### M05 — First Come First Served Scheduling (Student: Ibraheem)
- **Problem Solved:** Provides a true non-preemptive batch scheduling baseline with minimal context-switch overhead.
- **Internal Algorithm:** Every process receives a strictly monotonic 64-bit `p->seq` in `allocproc()`, refreshed to the ready-queue tail in `schedx_on_wakeup()` when waking from `SLEEPING`. `pick_fcfs()` chooses the `RUNNABLE` process with the smallest `p->seq`. Under `SCHED_FCFS`, `schedx_should_preempt()` returns `0` on timer ticks unless `p->killed` is set (true non-preemptive execution while keeping `ticks`, `kill`, and CPU limits active).
- **Files & Syscalls:** `kernel/schedx.c` — `setsched(SCHED_FCFS, 0)`.
- **Command & Test:** `fcfstest` (`CPUS=1`: 3 CPU jobs ran strictly sequentially `[3..11]`, `[11..19]`, `[19..27]` with `sw=1` each).

### M06 — Runtime Scheduling Policy Selection (Student: Ibraheem)
- **Problem Solved:** Eliminates kernel recompilation and rebooting when switching policies.
- **Internal Algorithm:** `schedx_set_policy(policy, param)` validates inputs, updates policy parameters under `schedx_lock`, and publishes `schedx_cfg.policy` **last** with `__ATOMIC_RELEASE` so concurrent CPUs (`__ATOMIC_ACQUIRE`) never see partially updated state. Normalizes only transient fields (`slice_ticks`, `wait_since_run`, `eff_prio`, MLFQ level) while **never resetting historical accounting**.
- **Files & Syscalls:** `kernel/schedx.h`, `kernel/schedx.c`, `kernel/proc.c`, `user/schedctl.c` — `setsched()`, `getschedstats()`.
- **Command & Test:** `schedctl status`, `schedctl test` (`CPUS=3`: passed live switching across all policies under concurrent load).

### M07 — Process Performance Analyzer (Student: Sajid)
- **Problem Solved:** Stock xv6 provides no per-process timing, latency, or CPU utilization metrics.
- **Internal Algorithm:** Tracks `ctime`, `first_run_tick`, `etime`, `rtime`, `wtime`, `stime`, `ctx_switches` in `struct proc` and online-only `busy_ticks`/`idle_ticks` in `struct cpu`. `kwaitx()` copies `struct proc_metrics` to user space before `freeproc()`. `schedx_get_procinfo()` snapshots active processes under `wait_lock -> p->lock` and calls `copyout()` only after releasing locks.
- **Files & Syscalls:** `kernel/proc.h`, `kernel/proc.c`, `kernel/schedx.c`, `user/ps.c` — `waitx()`, `getprocinfo()`, `getschedstats()`.
- **Command & Test:** `ps`, `ps test` (`CPUS=1`: CPU child `cpu=11, turn=11`; Sleep child `slp=10, wait=1, turn=11`).

### M08 — Scheduling Benchmark and Comparison Tool (Student: Sajid)
- **Problem Solved:** Provides reproducible, side-by-side empirical evaluation of all policies on identical workloads.
- **Internal Algorithm:** Runs identical 4-worker batches (CPU-Bound, IO/Sleep-Bound, Mixed) under `RR(Q=1)`, `RR(Q=4)`, `FCFS`, `PRIO+Age(4)`, and `MLFQ(40)`, collecting worker-only metrics via `waitx()` and delta system utilization via `getschedstats()`.
- **Files & Command:** `user/schedbench.c` — `schedbench [cpu|io|mixed]`.

### M09 — CPU Time Limit Manager (Student: Abu Bakar)
- **Problem Solved:** Stops runaway CPU-bound processes (including infinite loops under FCFS) from monopolizing the CPU forever.
- **Internal Algorithm:** `setcpulimit(pid, max_ticks)` sets `p->cpu_limit` (rejecting `initproc` PID 1 and negative values). In `schedx_tick()`, when `p->state == RUNNING` and `p->rtime >= p->cpu_limit`, the kernel sets `p->limit_killed = LIMIT_CPU` and `p->killed = 1`; `usertrap()` then cleanly terminates the process via `kexit(-1)` in process context. Inherited on `kfork()`.
- **Files & Syscalls:** `kernel/schedx.c`, `kernel/sysproc.c` — `setcpulimit(pid, max_ticks)`.
- **Command & Test:** `cpulimittest` (`RR limit=8 -> rtime=8`, `FCFS limit=6 -> rtime=6`, sleeper unaffected).

### M10 — Process Memory Limit Manager (Student: Abu Bakar)
- **Problem Solved:** Stops any process from exhausting system memory via eager `sbrk`, lazy `sbrklazy`, `malloc`, `exec`, or `fork`.
- **Internal Algorithm:** `setmemlimit(pid, max_bytes)` caps user virtual address-space size `p->sz` (rejecting `initproc`, values `> TRAPFRAME`, and limits `< p->sz`). `schedx_check_mem_limit()` uses a lock-free atomic load and is enforced in `growproc()`, `sys_sbrk()` (lazy branch), `vmfault()`, `kexec()`, and `kfork()`.
- **Files & Syscalls:** `kernel/schedx.c`, `kernel/proc.c`, `kernel/sysproc.c`, `kernel/vm.c`, `kernel/exec.c` — `setmemlimit(pid, max_bytes)`.
- **Command & Test:** `memlimittest` (all 5 checks passed on `CPUS=3`).

---

## 4. Technical Challenges & Real Solutions Implemented

1. **False Aging of Sleeping Processes (`clockintr()` Ordering):** Initially, calling `schedx_tick()` *after* `wakeup(&ticks)` caused `pause()` sleepers to look `RUNNABLE` for one tick and get aged. **Solution:** Moved `schedx_tick()` *before* `acquire(&tickslock); ticks++; wakeup(&ticks);` in `kernel/trap.c`.
2. **Instant Re-Demotion on MLFQ Boost Tick:** A process `RUNNING` on the exact boost tick got boosted to `Q0` in `clockintr()` and immediately demoted to `Q1` by `schedx_on_timer_tick()` in the same trap. **Solution:** Start `mlfq_level_ticks = -1` for currently `RUNNING` processes during a boost so the pre-boost tick brings it cleanly to `0`.
3. **Offline CPUs Diluting Utilization:** `NCPU = 8` caused offline harts `3..7` to accumulate `idle_ticks`. **Solution:** Added `cpus[i].online` (`schedx_cpu_online(cpuid())` in `kernel/main.c`) so only booted harts are accounted.
4. **Deadlock-Free Memory Check in `vmfault()`/`copyout()`:** `kwait()` calls `copyout()` while holding `wait_lock` + `pp->lock`. **Solution:** Made `schedx_check_mem_limit()` lock-free using `__atomic_load_n` / `__atomic_store_n`.
5. **xv6 4 KB User Stack (`USERSTACK = 1`):** Placing `struct proc_info[64]` (~6 KB) on the stack causes a user stack fault. **Solution:** Allocated process tables in `static` BSS memory in `ps.c` and test programs.

---

## 5. Known Limitations & Future Work

- **Limitations:** Tick-level accounting (~0.1s resolution, no cycle-level latency); single-core strict ordering (`CPUS=1`) vs. parallel multi-core dispatch (`CPUS=3`); memory limits cap `p->sz` (virtual size) rather than physical RSS; no multi-user root/UID permission system in stock xv6.
- **Future Work:** Cycle-accurate `r_time()` accounting, per-CPU run queues with work-stealing load balancing, RSS physical page accounting, and CPU throttling (sleep-based) as an alternative to termination.

---

## 6. Teacher Presentation Script (5-Minute Group Pitch)

1. **Opening (Ibraheem — 45s):** *"Good morning. Our project is **SchedX**, an upgraded process scheduling and resource-management subsystem built inside the real MIT xv6-RISC-V kernel. Stock xv6 only supports a fixed 1-tick Round-Robin scan with no metrics and no resource limits. We built one unified, runtime-switchable scheduler framework with 4 policies, live performance analysis, benchmarking, and CPU/memory enforcement—while keeping 100% compatibility with stock xv6's `usertests`."*
2. **Priority & Aging (Huzaifa — 45s):** *"I implemented Priority Scheduling (`0..31`) and Dynamic Priority Aging. High-priority tasks finish first, equal priorities share CPU via round-robin, and waiting low-priority tasks gradually gain effective priority without ever aging sleeping processes."*
3. **MLFQ & Configurable RR (Haseeb — 45s):** *"I implemented 4-level MLFQ (`Q0..Q3`, quanta `1,2,4,8`) with anti-gaming cumulative tick tracking and periodic boosts so interactive jobs stay fast automatically, plus Configurable Round Robin (`1..100` ticks)."*
4. **FCFS & Live Switching (Ibraheem — 45s):** *"I implemented true non-preemptive FCFS using monotonic arrival sequence numbers and atomic runtime policy switching via `schedctl`, preserving all historical metrics across switches."*
5. **Analyzer & Benchmarks (Sajid — 45s):** *"I instrumented the kernel with `waitx`, `getprocinfo`, and `getschedstats`, and built `ps` and `schedbench` to compare all policies empirically—showing why no single policy is universally best."*
6. **CPU & Memory Limits + Closing (Abu Bakar — 45s):** *"I added kernel-enforced CPU tick limits (which safely stop runaway loops even under FCFS) and memory limits enforced across eager `sbrk`, lazy `sbrklazy`, `vmfault`, `exec`, and `fork`. Everything compiles with zero warnings under `-Wall -Werror` and passes all 10 module suites plus stock `usertests`. We are ready to demonstrate live in QEMU."*
