# SchedX — System Call Interface Design (`SYSCALL_DESIGN.md`)

> **Status:** Design Specification (Pre-Implementation — Awaiting Approval)  
> **Baseline:** Existing xv6 defines `SYS_fork` (1) through `SYS_sync` (22) in `kernel/syscall.h` [Existing]. All SchedX system calls below are **[Proposed SchedX]** and append starting at `23`.

---

## 1. Registration Checklist (Per Syscall)

Adding any SchedX syscall requires consistent updates across 5 existing files (plus the shared header `kernel/schedx.h` [Proposed]):
1. `kernel/syscall.h` [Existing] — `#define SYS_<name> <num>`
2. `kernel/syscall.c` [Existing] — `extern uint64 sys_<name>(void);` and `[SYS_<name>] = sys_<name>,`
3. `kernel/sysproc.c` [Existing] — `uint64 sys_<name>(void)` argument parsing (`argint`/`argaddr`) and delegation
4. `user/usys.pl` [Existing] — `entry("<name>");` (generates `user/usys.S` assembly stub)
5. `user/user.h` [Existing] — user-space C prototype and forward struct declarations

---

## 2. Shared User/Kernel Data Structures (`kernel/schedx.h` [Proposed])

```c
// [Proposed SchedX] Shared between kernel and user programs
#define SCHED_RR       0
#define SCHED_FCFS     1
#define SCHED_PRIORITY 2
#define SCHED_MLFQ     3

#define PRIO_MIN       0   // highest priority
#define PRIO_MAX       31  // lowest priority
#define PRIO_DEFAULT   15

#define MLFQ_LEVELS    4

struct sched_config {
  int policy;
  int rr_quantum;
  int aging_enabled;
  int aging_interval;
  int mlfq_boost_ticks;
  int mlfq_quanta[MLFQ_LEVELS];
};

struct proc_metrics {
  uint ctime;
  int first_run_tick;
  uint etime;
  uint rtime;
  uint wtime;
  uint stime;
  uint ctx_switches;
  int limit_killed;   // 0 = normal, 1 = killed by CPU limit
};

struct proc_info {
  int pid;
  int ppid;
  int state;          // enum procstate value
  char name[16];
  int base_prio;
  int eff_prio;
  int mlfq_level;
  uint ctime;
  int first_run_tick;
  uint rtime;
  uint wtime;
  uint stime;
  uint ctx_switches;
  uint64 sz;
  uint cpu_limit;
  uint64 mem_limit;
};

struct sched_stats {
  struct sched_config cfg;
  uint total_ticks;
  int ncpus;
  uint cpu_busy_ticks[NCPU];
  uint cpu_idle_ticks[NCPU];
  uint total_ctx_switches;
};
```

> **Stack Safety Note:** `struct proc_info` is ~96 bytes, so `struct proc_info table[NPROC]` is ~6 KB — larger than xv6's 4 KB user stack (`USERSTACK = 1`). User programs calling `getprocinfo()` MUST place the buffer in `static` (BSS) storage or `malloc()` memory.

---

## 3. Proposed System Calls (`23..30`)

### 3.1 `SYS_setsched` (23) — Runtime Policy & Parameter Control (M06, M04, M02, M03)
- **User Signature:** `int setsched(int policy, int param);`
- **Kernel Handler:** `sys_setsched()` [Proposed] -> `schedx_set_policy(policy, param)` [Proposed]
- **Arguments:**
  - `a0` (`policy`): `SCHED_RR` (0), `SCHED_FCFS` (1), `SCHED_PRIORITY` (2), or `SCHED_MLFQ` (3).
  - `a1` (`param`): Policy-specific optional parameter:
    - `SCHED_RR`: `param > 0` sets `rr_quantum` (`1..100`); `param == 0` keeps current quantum.
    - `SCHED_PRIORITY`: `param > 0` sets `aging_interval` (`1..1000`) and enables aging; `param == -1` disables aging; `param == 0` keeps current aging settings.
    - `SCHED_MLFQ`: `param > 0` sets `mlfq_boost_ticks` (`10..1000`); `param == 0` keeps current boost interval.
    - `SCHED_FCFS`: `param` must be `0` (ignored).
- **Behavior:** Switches policy safely without resetting historical process/CPU metrics. Normalizes transient per-process slice/aging/MLFQ state.
- **Return:** `0` on success; `-1` on invalid policy or out-of-range `param`.

### 3.2 `SYS_getschedstats` (24) — Scheduler Config & CPU Utilization Snapshot (M06, M07)
- **User Signature:** `int getschedstats(struct sched_stats *st);`
- **Kernel Handler:** `sys_getschedstats()` [Proposed] -> `schedx_get_stats(addr)` [Proposed]
- **Arguments:** `a0` (`st`): User pointer to `struct sched_stats`.
- **Behavior:** Snapshots `schedx_cfg`, global `ticks`, `NCPU` / active CPUs, and per-CPU `busy_ticks`/`idle_ticks`, then copies to user space via `copyout(p->pagetable, p->sz, addr, ...)`.
- **Return:** `0` on success; `-1` if `addr == 0` or `copyout()` fails.

### 3.3 `SYS_setpriority` (25) — Set Process Base Priority (M01)
- **User Signature:** `int setpriority(int pid, int prio);`
- **Kernel Handler:** `sys_setpriority()` [Proposed] -> `schedx_set_priority(pid, prio)` [Proposed]
- **Arguments:**
  - `a0` (`pid`): Target PID (`0` means caller `myproc()->pid`).
  - `a1` (`prio`): New base priority in `[PRIO_MIN (0) .. PRIO_MAX (31)]`.
- **Behavior:** Acquires target `p->lock`, updates `p->base_prio = prio`, `p->eff_prio = prio`, and resets `p->wait_since_run = 0`.
- **Return:** Previous `base_prio` (`0..31`) on success; `-1` if `prio` out of range or `pid` not found.

### 3.4 `SYS_getpriority` (26) — Query Process Priority (M01)
- **User Signature:** `int getpriority(int pid);`
- **Kernel Handler:** `sys_getpriority()` [Proposed] -> `schedx_get_priority(pid)` [Proposed]
- **Arguments:** `a0` (`pid`): Target PID (`0` means caller).
- **Return:** Target process's current `eff_prio` (`0..31`) on success; `-1` if `pid` not found.

### 3.5 `SYS_waitx` (27) — Wait with Full Process Metrics (M07, M08)
- **User Signature:** `int waitx(int *status, struct proc_metrics *m);`
- **Kernel Handler:** `sys_waitx()` [Proposed] -> `kwaitx(status_addr, metrics_addr)` [Proposed] in `kernel/proc.c`
- **Arguments:**
  - `a0` (`status`): Optional user pointer for exit status (`0` allowed, same as `wait`).
  - `a1` (`m`): Optional user pointer for `struct proc_metrics` (`0` allowed).
- **Behavior:** Follows the exact locking protocol of `kwait()` [Existing] (`wait_lock` then `pp->lock`). When a `ZOMBIE` child is found, copies `pp->xstate` (if `status != 0`) and `struct proc_metrics` (if `m != 0`) to user space via `copyout()` **before** calling `freeproc(pp)`.
- **Return:** Reaped child PID on success; `-1` if caller has no children, is killed, or `copyout()` fails.

### 3.6 `SYS_getprocinfo` (28) — Active Process Table Snapshot (M07)
- **User Signature:** `int getprocinfo(struct proc_info *buf, int max);`
- **Kernel Handler:** `sys_getprocinfo()` [Proposed] -> `schedx_get_procinfo(addr, max)` [Proposed]
- **Arguments:**
  - `a0` (`buf`): User array of `struct proc_info`.
  - `a1` (`max`): Maximum number of entries to copy (`1..NPROC`).
- **Behavior:** Scans `proc[0..NPROC-1]`. For each slot, briefly acquires `p->lock`; if `p->state != UNUSED`, copies fields into a local kernel `struct proc_info` (reading `ppid` safely with `wait_lock` or caching `ppid`), releases `p->lock`, and `copyout()`s the entry to user space (never calling `copyout()` while holding `p->lock` because `copyout()` can trigger `vmfault()`/`kalloc()`!).
- **Return:** Number of active process entries copied (`0..max`); `-1` if `max <= 0` or `copyout()` fails.

### 3.7 `SYS_setcpulimit` (29) — Set Per-Process CPU Tick Cap (M09)
- **User Signature:** `int setcpulimit(int pid, uint max_ticks);`
- **Kernel Handler:** `sys_setcpulimit()` [Proposed] -> `schedx_set_cpu_limit(pid, max_ticks)` [Proposed]
- **Arguments:**
  - `a0` (`pid`): Target PID (`0` = caller).
  - `a1` (`max_ticks`): Maximum CPU ticks allowed (`0` removes limit).
- **Behavior:** Rejects `initproc` (PID 1). Sets `p->cpu_limit = max_ticks` under `p->lock`. If `max_ticks > 0 && p->rtime >= max_ticks`, immediately sets `p->limit_killed = 1` and `p->killed = 1`.
- **Return:** `0` on success; `-1` if `pid` not found or target is `initproc`.

### 3.8 `SYS_setmemlimit` (30) — Set Per-Process Memory Cap (M10)
- **User Signature:** `int setmemlimit(int pid, uint64 max_bytes);`
- **Kernel Handler:** `sys_setmemlimit()` [Proposed] -> `schedx_set_mem_limit(pid, max_bytes)` [Proposed]
- **Arguments:**
  - `a0` (`pid`): Target PID (`0` = caller).
  - `a1` (`max_bytes`): Maximum user address-space size in bytes (`0` removes limit).
- **Behavior:** Rejects `initproc` (PID 1) and rejects `max_bytes > 0 && max_bytes < p->sz` (cannot set a limit below already-allocated memory). Updates `p->mem_limit = max_bytes` under `p->lock`.
- **Return:** `0` on success; `-1` on invalid target or `max_bytes < p->sz`.

---

## 4. Safety & Error-Handling Guarantees

- **No `copyout()` while holding spinlocks:** Because `copyout()` in modern xv6 calls `vmfault()` -> `kalloc()`, `sys_getprocinfo()` and `sys_getschedstats()` MUST copy data into a small stack/temporary kernel struct, release spinlocks, and only then call `copyout()`.
- **Overflow protection:** All size additions (`addr + n`, `sz + n`) check `new_sz < old_sz` and `new_sz > TRAPFRAME` before comparing against `p->mem_limit`.
- **Baseline compatibility:** Existing syscalls `1..22` retain identical numbers, signatures, and return values.
