# SchedX — Kernel Architecture (`KERNEL_ARCHITECTURE.md`)

> **Status:** Design Specification (Pre-Implementation — Awaiting Approval)  
> **Conventions:** All functions and structures from the existing repository are tagged **[Existing xv6]**. All new functions, fields, and files are tagged **[Proposed SchedX]**.

---

## 1. High-Level Architecture Diagram

```mermaid
flowchart TB
    subgraph UserSpace["User Space (user/)"]
        CLI["schedctl / ps / setprio / schedbench [Proposed]"]
        APPS["Standard xv6 Apps (sh, usertests, etc.) [Existing]"]
    end

    subgraph TrapSyscall["Trap & Syscall Boundary"]
        SYSC["syscall() -> sysproc.c [Existing + Proposed Handlers]"]
        UTRAP["usertrap() / kerneltrap() [Existing + Preempt Hook]"]
        CLK["clockintr() [Existing + Hart-0 Tick Hook]"]
    end

    subgraph SchedXCore["Unified Scheduler Framework (kernel/schedx.c [Proposed])"]
        CFG["schedx_config + schedx_lock [Proposed]"]
        PICK["schedx_pick_next() [Proposed]<br/>RR | FCFS | PRIORITY | MLFQ"]
        PRE["schedx_should_preempt() [Proposed]"]
        TICK["schedx_tick() [Proposed]<br/>Accounting | Aging | MLFQ | CPU Limit"]
        MEM["schedx_check_mem_limit() [Proposed]"]
    end

    subgraph KernelCore["Core xv6 Kernel [Existing]"]
        SCHED["scheduler() / sched() / yield() (proc.c)"]
        LIFE["allocproc / kfork / kexit / kwait / sleep / wakeup (proc.c)"]
        VM["sys_sbrk / growproc / vmfault / kexec (sysproc.c, proc.c, vm.c, exec.c)"]
    end

    CLI --> SYSC
    APPS --> SYSC
    SYSC --> CFG
    SYSC --> LIFE
    SYSC --> VM

    CLK -->|"hart 0, after tickslock release"| TICK
    UTRAP -->|"which_dev == 2"| PRE
    PRE -->|"yes -> yield()"| SCHED

    SCHED --> PICK
    PICK --> CFG
    VM --> MEM
```

---

## 2. Common Scheduler Interface (`kernel/schedx.c` [Proposed])

All scheduling policies plug into one unified `scheduler()` loop in `kernel/proc.c` [Existing] via the following proposed kernel interface:

| Proposed Function | Called From | Purpose |
| :--- | :--- | :--- |
| `void schedx_init(void)` | `main()` in `kernel/main.c` [Existing] (hart 0) | Initializes `schedx_lock`, global `schedx_cfg` defaults (`SCHED_RR`, `rr_quantum = 1`), and monotonic sequence generator `next_seq`. |
| `void schedx_proc_init(struct proc *p)` | `allocproc()` in `kernel/proc.c` [Existing] (`p->lock` held) | Initializes `ctime`, `seq`, `first_run_tick = -1`, `base_prio = eff_prio = PRIO_DEFAULT`, `mlfq_level = 0`, `cpu_limit = 0`, `mem_limit = 0`, and zeroes all tick counters. |
| `void schedx_proc_fork(struct proc *parent, struct proc *child)` | `kfork()` in `kernel/proc.c` [Existing] | Copies inheritable policy/limit attributes (`base_prio`, `eff_prio = base_prio`, `mem_limit`, `cpu_limit` — see Section 10 open decisions) to `child`; keeps `child` accounting counters fresh (`0`) and `mlfq_level = 0`. |
| `void schedx_on_wakeup(struct proc *p)` | `wakeup()` in `kernel/proc.c` [Existing] (`p->lock` held) | Refreshes `p->mlfq_seq = alloc_seq()` and resets `p->wait_since_run = 0` when transitioning `SLEEPING -> RUNNABLE`. |
| `void schedx_on_sleep(struct proc *p)` | `sleep()` in `kernel/proc.c` [Existing] (`p->lock` held) | Resets `p->slice_ticks = 0` (process voluntarily yielded CPU) while **preserving** `p->mlfq_level_ticks` (anti-gaming). |
| `void schedx_on_exit(struct proc *p)` | `kexit()` in `kernel/proc.c` [Existing] (`p->lock` held) | Records `p->etime = ticks` before entering `ZOMBIE`. |
| `struct proc *schedx_pick_next(struct cpu *c)` | `scheduler()` in `kernel/proc.c` [Existing] | Dispatches to `pick_rr`, `pick_fcfs`, `pick_priority`, or `pick_mlfq` based on active policy. Returns chosen `RUNNABLE` process **with `p->lock` held**, or `0` if none. |
| `int schedx_should_preempt(struct proc *p)` | `usertrap()` & `kerneltrap()` in `kernel/trap.c` [Existing] | Evaluates whether `p` must call `yield()` on timer interrupt (`which_dev == 2`). |
| `void schedx_tick(void)` | `clockintr()` in `kernel/trap.c` [Existing] (hart 0 only, **after** releasing `tickslock`) | Performs per-tick accounting (`rtime`, `wtime`, `stime`, CPU `busy_ticks`/`idle_ticks`), priority aging, MLFQ boost timer, and CPU-limit checks. |
| `int schedx_set_policy(int policy, int param)` | `sys_setsched()` in `kernel/sysproc.c` [Proposed] | Validates and atomically switches active policy/parameter; normalizes transient scheduling state without resetting historical accounting. |
| `int schedx_check_mem_limit(struct proc *p, uint64 new_sz)` | `sys_sbrk()`, `growproc()`, `vmfault()`, `kexec()`, `kfork()` | Returns `0` if `p->mem_limit == 0 || new_sz <= p->mem_limit`, else `-1`. |

---

## 3. Process & CPU Metadata (`kernel/proc.h` [Existing + Proposed Fields])

### 3.1 Proposed Additions to `struct proc`
All fields below are protected by `p->lock` (matching xv6's existing `p->state`/`p->killed` discipline):

```c
// [Proposed SchedX] Scheduling & Policy Metadata (protected by p->lock)
uint64 seq;               // Monotonic creation order (for FCFS & tie-breaking)
int slice_ticks;          // Ticks consumed in current continuous dispatch slice
int base_prio;            // Static base priority: 0 (highest) .. 31 (lowest)
int eff_prio;             // Dynamic effective priority (boosted by aging)
uint wait_since_run;      // Consecutive RUNNABLE ticks since last dispatch (for aging)
int mlfq_level;           // Current MLFQ queue: 0 (highest) .. 3 (lowest)
int mlfq_level_ticks;     // Cumulative CPU ticks used at current mlfq_level (anti-gaming)
uint64 mlfq_seq;          // Monotonic enqueue order within current mlfq_level

// [Proposed SchedX] Historical Performance Accounting (NEVER reset on policy switch)
uint ctime;               // Global tick when process was allocated in allocproc()
int first_run_tick;       // Global tick of first dispatch (-1 until first run)
uint etime;               // Global tick when process entered ZOMBIE in kexit()
uint rtime;               // Total ticks spent in RUNNING state
uint wtime;               // Total ticks spent in RUNNABLE state
uint stime;               // Total ticks spent in SLEEPING state
uint ctx_switches;        // Number of times scheduler() switched into this process

// [Proposed SchedX] Resource Limits
uint cpu_limit;           // Max CPU ticks allowed (0 = unlimited)
uint64 mem_limit;         // Max user memory size in bytes (0 = unlimited)
int limit_killed;         // 0 = normal, 1 = killed by CPU limit
```

### 3.2 Proposed Additions to `struct cpu`
```c
// [Proposed SchedX] Per-CPU Accounting & RR Fairness
uint busy_ticks;          // Ticks observed with c->proc != 0
uint idle_ticks;          // Ticks observed with c->proc == 0
int rr_cursor;            // Last proc[] index inspected by this CPU for RR/tie-breaking
```

---

## 4. Locking Invariants & Context-Switch Safety

Stock xv6 enforces strict lock invariants verified by `sched()` (`holding(&p->lock)`, `mycpu()->noff == 1`, `p->state != RUNNING`, `!intr_get()`). SchedX preserves every existing invariant and enforces the following **global lock order**:

1. `wait_lock` [Existing]
2. `tickslock` [Existing] — **NEVER held while acquiring `schedx_lock` or `p->lock`**
3. `schedx_lock` [Proposed] — **NEVER held while acquiring `p->lock` or calling `swtch()`**
4. `p->lock` [Existing] — **At most ONE `p->lock` held at a time** (except strictly ascending `proc[]` index if Option A were used; we adopt **Option B: lockless/single-lock scan + verify** so at most **one** `p->lock` is ever held!)

### 4.1 Safe Lockless-Candidate + Lock-Verify Selection (`schedx_pick_next`)
To eliminate AB-BA deadlocks across CPUs without needing a global process-table lock:
1. Read `policy` via `__atomic_load_n(&schedx_cfg.policy, __ATOMIC_ACQUIRE)`.
2. Scan `proc[0..NPROC-1]` (starting from `(c->rr_cursor + 1) % NPROC` for RR/tie-breaking):
   - Acquire `p->lock`, check `p->state == RUNNABLE`, read its scheduling key (`seq`, `eff_prio`, `mlfq_level`, `mlfq_seq`), and immediately `release(&p->lock)`.
   - Track the best candidate index `best_idx` locally.
3. If `best_idx >= 0`, acquire `proc[best_idx].lock`:
   - Re-verify `proc[best_idx].state == RUNNABLE` (another CPU could have picked it in the interim).
   - If still `RUNNABLE`: update `c->rr_cursor = best_idx`, record `first_run_tick` (if `-1`), increment `ctx_switches`, reset `wait_since_run = 0`, `eff_prio = base_prio`, `slice_ticks = 0`, and return `&proc[best_idx]` **with `p->lock` still held** to `scheduler()`.
   - If stolen by another CPU: `release(&proc[best_idx].lock)` and retry (bounded to e.g. 2 retries before returning `0` to the outer `scheduler()` loop).
4. `scheduler()` sets `p->state = RUNNING`, `c->proc = p`, calls `swtch(&c->context, &p->context)`, sets `mycpu()->intena = 0`, `c->proc = 0`, and releases `p->lock` — **identical to stock xv6**.

> **Why this is completely safe:** No extra lock is ever held across `swtch()`, `mycpu()->noff` stays exactly `1` on entry to `sched()`, and no two `p->lock`s are ever held simultaneously.

---

## 5. Policy Semantics & Enqueue/Dequeue Behavior

Because xv6 stores all processes in the fixed array `proc[NPROC]`, "enqueue" corresponds to transitioning into `RUNNABLE` (in `userinit`, `kfork`, `yield`, `wakeup`, `kkill`) and "dequeue" corresponds to `schedx_pick_next()` transitioning `RUNNABLE -> RUNNING`.

### 5.1 Configurable Round Robin (`SCHED_RR`, M04)
- **Pick rule:** First `RUNNABLE` process encountered scanning circularly from `(c->rr_cursor + 1) % NPROC`.
- **Preemption rule:** On timer tick (`which_dev == 2`), `p->slice_ticks` is incremented; `schedx_should_preempt(p)` returns `1` iff `p->slice_ticks >= rr_quantum` (or `killed(p)`).
- **Default (`rr_quantum = 1`):** Preempts on every tick, matching stock xv6 behavior.

### 5.2 First Come First Served (`SCHED_FCFS`, M05)
- **Pick rule:** `RUNNABLE` process with the smallest `p->seq` (strictly monotonic creation order assigned in `allocproc()`).
- **Preemption rule:** `schedx_should_preempt(p)` returns `0` on timer ticks unless `killed(p)` is non-zero.
- **Voluntary release:** Process relinquishes CPU only on `sleep()`, `kexit()`, or `killed(p)` (e.g., `kkill()` or M09 CPU limit).
- **Multicore note:** On `CPUS=1`, guarantees strict serial FCFS. On `CPUS=3`, up to 3 oldest `RUNNABLE` processes run concurrently.

### 5.3 Priority-Based Scheduling & Dynamic Priority Aging (`SCHED_PRIORITY`, M01 + M02)
- **Pick rule:** `RUNNABLE` process with the lowest `p->eff_prio` (`0` = highest, `31` = lowest). Ties are broken by circular `rr_cursor` order (round-robin among equal-priority peers).
- **Preemption rule:** On timer tick, `schedx_should_preempt(p)` returns `1` if:
  1. Any `RUNNABLE` process has `eff_prio < p->eff_prio` (higher priority arrived/aged), OR
  2. `p->slice_ticks >= rr_quantum` (fair RR sharing among equal-priority processes).
- **Dynamic Aging (M02):** On every hart-0 tick in `schedx_tick()`, for every `p` with `p->state == RUNNABLE`:
  - `p->wait_since_run++`.
  - If `aging_enabled && p->wait_since_run >= aging_interval`: `p->wait_since_run = 0`; if `p->eff_prio > PRIO_MIN`, `p->eff_prio--`.
  - When `p` is dispatched by `schedx_pick_next()`, `p->wait_since_run = 0` and `p->eff_prio = p->base_prio`.
  - `SLEEPING` processes are **not** aged.

### 5.4 Multilevel Feedback Queue (`SCHED_MLFQ`, M03)
- **Queues:** 4 logical levels `0` (highest) to `3` (lowest) with quanta `mlfq_quanta = {1, 2, 4, 8}` ticks.
- **Admission:** New processes (`allocproc`/`kfork`) enter `mlfq_level = 0`, `mlfq_level_ticks = 0`, `mlfq_seq = alloc_seq()`.
- **Pick rule:** Select `RUNNABLE` process with the smallest `p->mlfq_level`; break ties within the same level by smallest `p->mlfq_seq` (FIFO/RR within queue).
- **Demotion & Anti-Gaming:**
  - On each timer tick while `p` is `RUNNING`: `p->slice_ticks++` and `p->mlfq_level_ticks++`.
  - When `p->mlfq_level_ticks >= mlfq_quanta[p->mlfq_level]`: demote `p->mlfq_level = min(p->mlfq_level + 1, 3)`, reset `p->mlfq_level_ticks = 0`, `p->slice_ticks = 0`, assign fresh `p->mlfq_seq = alloc_seq()`, and preempt (`yield()`).
  - If `p` calls `sleep()` before reaching `mlfq_quanta[p->mlfq_level]`: `p` stays in `p->mlfq_level`, resets `p->slice_ticks = 0`, and **retains** `p->mlfq_level_ticks` so repeated short sleeps cannot game `Q0` forever.
- **Higher-Queue Preemption:** On timer tick, if any `RUNNABLE` process has `mlfq_level < p->mlfq_level`, `schedx_should_preempt(p)` returns `1` so interactive `Q0` jobs preempt `Q3` hogs promptly.
- **Periodic Priority Boost:** Hart 0 increments `mlfq_boost_counter` each tick; when it reaches `mlfq_boost_ticks` (default `50`), reset counter to `0` and set `mlfq_level = 0`, `mlfq_level_ticks = 0`, `slice_ticks = 0` for all active (`state != UNUSED`) processes.

---

## 6. Runtime Policy-Switching Behavior (M06)

When `schedx_set_policy(new_policy, param)` runs:
1. Validate `new_policy` (`0..3`) and `param` bounds; return `-1` if invalid.
2. Acquire `schedx_lock`, update `schedx_cfg.policy` (with `__ATOMIC_RELEASE`) and optional parameter (`rr_quantum` for RR, `aging_interval`/`aging_enabled` for PRIORITY, `mlfq_boost_ticks` for MLFQ), reset `mlfq_boost_counter = 0`, release `schedx_lock`.
3. Normalize **only transient scheduling fields** across `proc[0..NPROC-1]` (acquiring/releasing each `p->lock` individually):
   - Reset `p->slice_ticks = 0`, `p->wait_since_run = 0`, `p->eff_prio = p->base_prio`.
   - If `new_policy == SCHED_MLFQ`: reset `p->mlfq_level = 0`, `p->mlfq_level_ticks = 0`, `p->mlfq_seq = alloc_seq()`.
4. **Historical Accounting Preservation Guarantee:** `ctime`, `first_run_tick`, `etime`, `rtime`, `wtime`, `stime`, `ctx_switches`, `cpu_limit`, `mem_limit`, and per-CPU `busy_ticks`/`idle_ticks` are **NEVER** modified or reset by a policy switch.

---

## 7. Timer Tick, Accounting & Resource Limit Flows

### 7.1 Tick & Accounting Flow (`clockintr` -> `schedx_tick`)
```mermaid
sequenceDiagram
    participant HW as RISC-V Timer (stimecmp)
    participant TRAP as clockintr() [Existing]
    participant SX as schedx_tick() [Proposed]
    participant PROC as proc[0..NPROC-1]

    HW->>TRAP: Supervisor Timer Interrupt (scause=0x8000000000000005)
    alt cpuid() == 0
        TRAP->>TRAP: acquire(tickslock); ticks++; wakeup(&ticks); release(tickslock)
        TRAP->>SX: schedx_tick() (tickslock NOT held)
        SX->>SX: For each CPU i: if cpus[i].proc != 0 busy_ticks++ else idle_ticks++
        loop Each p in proc[0..NPROC-1]
            SX->>PROC: acquire(p->lock)
            Note over SX,PROC: RUNNING -> rtime++ (+ check cpu_limit)<br/>RUNNABLE -> wtime++ (+ aging if SCHED_PRIORITY)<br/>SLEEPING -> stime++
            SX->>PROC: release(p->lock)
        end
        opt policy == SCHED_MLFQ && ++mlfq_boost_counter >= mlfq_boost_ticks
            SX->>PROC: Boost all active procs to mlfq_level = 0
        end
    end
    TRAP->>HW: w_stimecmp(r_time() + 1000000)
```

> **Note on per-running-process slice ticks:** Each hart updates its own running process's `slice_ticks` (and `mlfq_level_ticks` under MLFQ) inside `usertrap()`/`kerneltrap()` when `which_dev == 2 && myproc() != 0`, so every CPU accurately tracks its own running process's slice even on `CPUS=3`, while hart 0's `schedx_tick()` handles global `rtime`/`wtime`/`stime`, aging, boost, and CPU utilization without SMP double-counting.

### 7.2 CPU Time Limit Enforcement (M09)
- Checked in `schedx_tick()` (under `p->lock`) whenever `p->state == RUNNING`:
  - After `p->rtime++`, if `p->cpu_limit > 0 && p->rtime >= p->cpu_limit && p != initproc`:
    - Set `p->limit_killed = 1` and `p->killed = 1`.
- Termination occurs cleanly in `usertrap()` [Existing] (`if (killed(p)) kexit(-1);`) — never calling `kexit()` from interrupt context.

### 7.3 Memory Limit Enforcement (M10)
Checked via `schedx_check_mem_limit(p, new_sz)` at **all five** real memory allocation/growth paths in this repository:
1. **`sys_sbrk(n, SBRK_EAGER)` -> `growproc(n)`** ([kernel/proc.c](file:///wsl.localhost/Ubuntu-24.04/home/huzaifa/projects/SchedX-xv6-riscv/kernel/proc.c#L236)): check `sz + n` before `uvmalloc()`.
2. **`sys_sbrk(n, SBRK_LAZY)`** ([kernel/sysproc.c](file:///wsl.localhost/Ubuntu-24.04/home/huzaifa/projects/SchedX-xv6-riscv/kernel/sysproc.c#L54)): check `addr + n` before `myproc()->sz += n`.
3. **`vmfault()`** ([kernel/vm.c](file:///wsl.localhost/Ubuntu-24.04/home/huzaifa/projects/SchedX-xv6-riscv/kernel/vm.c#L459)): defense-in-depth check against `myproc()->mem_limit` before `kalloc()`/`mappages()`.
4. **`kexec()`** ([kernel/exec.c](file:///wsl.localhost/Ubuntu-24.04/home/huzaifa/projects/SchedX-xv6-riscv/kernel/exec.c#L132)): check final `sz` (ELF segments + stack + guard) before committing `p->pagetable`/`p->sz`; on exceedance, jump to `bad:` so the old process image remains intact and `exec()` returns `-1`.
5. **`kfork()`** ([kernel/proc.c](file:///wsl.localhost/Ubuntu-24.04/home/huzaifa/projects/SchedX-xv6-riscv/kernel/proc.c#L259)): check `p->sz` against child's inherited `mem_limit` (if inheritance is enabled).
