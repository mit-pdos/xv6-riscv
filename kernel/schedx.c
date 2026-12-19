#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "schedx.h"

extern struct proc proc[NPROC];
extern struct proc *initproc;
extern struct spinlock wait_lock;

// Global SchedX configuration, protected by schedx_lock.
// Lock ordering: wait_lock -> tickslock -> schedx_lock -> p->lock.
// Never hold schedx_lock while acquiring p->lock or calling swtch().
static struct spinlock schedx_lock;
static struct sched_config schedx_cfg;
static uint64 next_seq = 1;
static uint total_ctx_switches = 0;
static uint mlfq_boost_counter = 0;

// Lock-free monotonic sequence generator for arrival and queue ordering.
static uint64
schedx_alloc_seq(void)
{
  return __atomic_fetch_add(&next_seq, 1, __ATOMIC_RELAXED);
}

// Lock-free read of global ticks (safe to call while holding p->lock).
static uint
schedx_now_ticks(void)
{
  return __atomic_load_n(&ticks, __ATOMIC_RELAXED);
}

// Initialize global SchedX framework with baseline xv6-compatible defaults.
// Called once by hart 0 during main() after procinit().
void
schedx_init(void)
{
  initlock(&schedx_lock, "schedx");

  acquire(&schedx_lock);
  schedx_cfg.policy = SCHED_RR;
  schedx_cfg.rr_quantum = RR_QUANTUM_DEFAULT;
  schedx_cfg.aging_enabled = 1;
  schedx_cfg.aging_interval = AGING_INTERVAL_DEFAULT;
  schedx_cfg.mlfq_boost_ticks = MLFQ_BOOST_DEFAULT;
  schedx_cfg.mlfq_quanta[0] = 1;
  schedx_cfg.mlfq_quanta[1] = 2;
  schedx_cfg.mlfq_quanta[2] = 4;
  schedx_cfg.mlfq_quanta[3] = 8;
  release(&schedx_lock);

  for (int i = 0; i < NCPU; i++) {
    cpus[i].online = 0;
    cpus[i].busy_ticks = 0;
    cpus[i].idle_ticks = 0;
    cpus[i].rr_cursor = NPROC - 1;
  }
}

// Mark a hart as online once it completes boot initialization in main().
void
schedx_cpu_online(int id)
{
  if (id >= 0 && id < NCPU)
    __atomic_store_n(&cpus[id].online, 1, __ATOMIC_RELEASE);
}

// Initialize all SchedX metadata for a newly allocated process.
// Caller must hold p->lock.
void
schedx_proc_init(struct proc *p)
{
  uint64 seq = schedx_alloc_seq();

  p->seq = seq;
  p->slice_ticks = 0;
  p->base_prio = PRIO_DEFAULT;
  p->eff_prio = PRIO_DEFAULT;
  p->wait_since_run = 0;
  p->mlfq_level = 0;
  p->mlfq_level_ticks = 0;
  p->mlfq_seq = seq;

  p->ctime = schedx_now_ticks();
  p->first_run_tick = -1;
  p->etime = 0;
  p->rtime = 0;
  p->wtime = 0;
  p->stime = 0;
  p->ctx_switches = 0;

  p->cpu_limit = 0;
  __atomic_store_n(&p->mem_limit, 0, __ATOMIC_RELEASE);
  p->limit_killed = LIMIT_NONE;
}

// Clear all SchedX metadata when a process slot is freed in freeproc().
// Caller must hold p->lock.
void
schedx_proc_free(struct proc *p)
{
  p->seq = 0;
  p->slice_ticks = 0;
  p->base_prio = PRIO_DEFAULT;
  p->eff_prio = PRIO_DEFAULT;
  p->wait_since_run = 0;
  p->mlfq_level = 0;
  p->mlfq_level_ticks = 0;
  p->mlfq_seq = 0;

  p->ctime = 0;
  p->first_run_tick = -1;
  p->etime = 0;
  p->rtime = 0;
  p->wtime = 0;
  p->stime = 0;
  p->ctx_switches = 0;

  p->cpu_limit = 0;
  __atomic_store_n(&p->mem_limit, 0, __ATOMIC_RELEASE);
  p->limit_killed = LIMIT_NONE;
}

// Apply inherited scheduling and resource-limit attributes to a forked child.
// Caller must hold child->lock (and must NOT hold parent->lock).
void
schedx_proc_fork_inherit(struct proc *child, int base_prio, uint cpu_limit,
                         uint64 mem_limit)
{
  if (base_prio < PRIO_MIN || base_prio > PRIO_MAX)
    base_prio = PRIO_DEFAULT;

  child->base_prio = base_prio;
  child->eff_prio = base_prio;
  child->cpu_limit = cpu_limit;
  __atomic_store_n(&child->mem_limit, mem_limit, __ATOMIC_RELEASE);
}

// Lifecycle hook: called when a process transitions into SLEEPING.
// Caller must hold p->lock.
void
schedx_on_sleep(struct proc *p)
{
  p->slice_ticks = 0;
}

// Lifecycle hook: called when a process transitions SLEEPING -> RUNNABLE.
// Caller must hold p->lock.
// Updates ready-queue arrival sequence (p->seq) so woken processes join the
// tail of the FCFS ready queue rather than jumping ahead of waiting peers.
void
schedx_on_wakeup(struct proc *p)
{
  uint64 seq = schedx_alloc_seq();
  p->wait_since_run = 0;
  p->seq = seq;
  p->mlfq_seq = seq;
}

// Lifecycle hook: called when a process enters ZOMBIE in kexit().
// Caller must hold p->lock.
void
schedx_on_exit(struct proc *p)
{
  p->etime = schedx_now_ticks();
}

// Record per-hart timer tick for the currently running process.
void
schedx_on_timer_tick(struct proc *p)
{
  if (p == 0)
    return;

  int policy = __atomic_load_n(&schedx_cfg.policy, __ATOMIC_ACQUIRE);

  acquire(&p->lock);
  p->slice_ticks++;
  if (policy == SCHED_MLFQ)
    p->mlfq_level_ticks++;
  release(&p->lock);
}

// Check whether any RUNNABLE process has strictly higher priority (lower
// eff_prio value) than cur_prio. Caller must NOT hold any p->lock.
static int
has_higher_prio_runnable(int cur_prio)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->eff_prio < cur_prio) {
      release(&p->lock);
      return 1;
    }
    release(&p->lock);
  }
  return 0;
}

// Check whether any RUNNABLE process sits in a higher MLFQ queue (smaller
// mlfq_level) than cur_level. Caller must NOT hold any p->lock.
static int
has_higher_mlfq_runnable(int cur_level)
{
  struct proc *p;

  if (cur_level <= 0)
    return 0;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->mlfq_level < cur_level) {
      release(&p->lock);
      return 1;
    }
    release(&p->lock);
  }
  return 0;
}

// Decide whether the currently running process should yield on a timer tick.
// - SCHED_RR: preempt when slice_ticks >= rr_quantum.
// - SCHED_PRIORITY: preempt if a strictly higher-priority process is RUNNABLE,
//   or when slice_ticks >= rr_quantum (fair round-robin among equal priorities).
// - SCHED_MLFQ: demote and preempt when cumulative mlfq_level_ticks reaches the
//   level's quantum; also preempt if a higher-queue process is RUNNABLE.
int
schedx_should_preempt(struct proc *p)
{
  if (p == 0)
    return 0;

  int policy = __atomic_load_n(&schedx_cfg.policy, __ATOMIC_ACQUIRE);
  int quantum = __atomic_load_n(&schedx_cfg.rr_quantum, __ATOMIC_RELAXED);
  int slice;
  int is_killed;
  int cur_prio;
  int cur_level;
  int level_ticks;

  acquire(&p->lock);
  slice = p->slice_ticks;
  is_killed = p->killed;
  cur_prio = p->eff_prio;
  cur_level = p->mlfq_level;
  level_ticks = p->mlfq_level_ticks;

  if (is_killed) {
    release(&p->lock);
    return 1;
  }

  if (policy == SCHED_MLFQ) {
    if (cur_level < 0)
      cur_level = 0;
    if (cur_level >= MLFQ_LEVELS)
      cur_level = MLFQ_LEVELS - 1;
    int q = schedx_cfg.mlfq_quanta[cur_level];

    if (level_ticks >= q) {
      if (p->mlfq_level < MLFQ_LEVELS - 1)
        p->mlfq_level++;
      p->mlfq_level_ticks = 0;
      p->slice_ticks = 0;
      p->mlfq_seq = schedx_alloc_seq();
      release(&p->lock);
      return 1;
    }
    if (slice >= q) {
      p->slice_ticks = 0;
      p->mlfq_seq = schedx_alloc_seq();
      release(&p->lock);
      return 1;
    }
    release(&p->lock);
    return has_higher_mlfq_runnable(cur_level);
  }

  release(&p->lock);

  switch (policy) {
  case SCHED_FCFS:
    // Non-preemptive FCFS: do not preempt on timer ticks (killed already
    // handled above so kill() and CPU limits remain responsive).
    return 0;
  case SCHED_PRIORITY:
    if (slice >= quantum)
      return 1;
    return has_higher_prio_runnable(cur_prio);
  case SCHED_RR:
  default:
    return slice >= quantum;
  }
}

// Baseline Round-Robin candidate selection with circular cursor fairness.
// Returns a RUNNABLE process with p->lock held, or 0 if none exists.
static struct proc *
pick_rr(struct cpu *c)
{
  int start = (c->rr_cursor + 1) % NPROC;

  for (int i = 0; i < NPROC; i++) {
    int idx = (start + i) % NPROC;
    struct proc *p = &proc[idx];
    acquire(&p->lock);
    if (p->state == RUNNABLE) {
      c->rr_cursor = idx;
      return p;
    }
    release(&p->lock);
  }
  return 0;
}

// Priority-Based candidate selection (lower eff_prio = higher priority).
// Equal-priority ties are broken by circular rr_cursor order (round-robin).
// Uses single-lock scan + lock-verify to avoid holding multiple p->locks.
static struct proc *
pick_priority(struct cpu *c)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    int start = (c->rr_cursor + 1) % NPROC;
    int best_idx = -1;
    int best_prio = PRIO_MAX + 1;

    for (int i = 0; i < NPROC; i++) {
      int idx = (start + i) % NPROC;
      struct proc *p = &proc[idx];
      acquire(&p->lock);
      if (p->state == RUNNABLE && p->eff_prio < best_prio) {
        best_prio = p->eff_prio;
        best_idx = idx;
      }
      release(&p->lock);
    }

    if (best_idx < 0)
      return 0;

    struct proc *chosen = &proc[best_idx];
    acquire(&chosen->lock);
    if (chosen->state == RUNNABLE) {
      c->rr_cursor = best_idx;
      return chosen;
    }
    release(&chosen->lock);
  }
  return 0;
}

// MLFQ candidate selection: pick RUNNABLE process from the highest priority
// queue (smallest mlfq_level), breaking ties by earliest enqueue order
// (smallest mlfq_seq) for FIFO/RR fairness within each level.
static struct proc *
pick_mlfq(struct cpu *c)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    int best_idx = -1;
    int best_level = MLFQ_LEVELS + 1;
    uint64 best_seq = ~0ULL;

    for (int idx = 0; idx < NPROC; idx++) {
      struct proc *p = &proc[idx];
      acquire(&p->lock);
      if (p->state == RUNNABLE) {
        if (p->mlfq_level < best_level ||
            (p->mlfq_level == best_level && p->mlfq_seq < best_seq)) {
          best_level = p->mlfq_level;
          best_seq = p->mlfq_seq;
          best_idx = idx;
        }
      }
      release(&p->lock);
    }

    if (best_idx < 0)
      return 0;

    struct proc *chosen = &proc[best_idx];
    acquire(&chosen->lock);
    if (chosen->state == RUNNABLE) {
      c->rr_cursor = best_idx;
      return chosen;
    }
    release(&chosen->lock);
  }
  return 0;
}

// FCFS candidate selection: pick the RUNNABLE process with the earliest
// ready-queue arrival sequence (smallest p->seq). Monotonic uint64 seq
// guarantees deterministic ordering with no ties.
static struct proc *
pick_fcfs(struct cpu *c)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    int best_idx = -1;
    uint64 best_seq = ~0ULL;

    for (int idx = 0; idx < NPROC; idx++) {
      struct proc *p = &proc[idx];
      acquire(&p->lock);
      if (p->state == RUNNABLE && p->seq < best_seq) {
        best_seq = p->seq;
        best_idx = idx;
      }
      release(&p->lock);
    }

    if (best_idx < 0)
      return 0;

    struct proc *chosen = &proc[best_idx];
    acquire(&chosen->lock);
    if (chosen->state == RUNNABLE) {
      c->rr_cursor = best_idx;
      return chosen;
    }
    release(&chosen->lock);
  }
  return 0;
}

// Unified scheduler dispatch entry point called by scheduler() on each CPU.
// Returns chosen RUNNABLE process with p->lock held, or 0 if none is runnable.
struct proc *
schedx_pick_next(struct cpu *c)
{
  int policy = __atomic_load_n(&schedx_cfg.policy, __ATOMIC_ACQUIRE);
  struct proc *p = 0;

  switch (policy) {
  case SCHED_FCFS:
    p = pick_fcfs(c);
    break;
  case SCHED_PRIORITY:
    p = pick_priority(c);
    break;
  case SCHED_MLFQ:
    p = pick_mlfq(c);
    break;
  case SCHED_RR:
  default:
    p = pick_rr(c);
    break;
  }

  if (p != 0) {
    if (p->first_run_tick < 0)
      p->first_run_tick = (int)schedx_now_ticks();
    p->ctx_switches++;
    p->slice_ticks = 0;
    p->wait_since_run = 0;
    p->eff_prio = p->base_prio;
    __atomic_fetch_add(&total_ctx_switches, 1, __ATOMIC_RELAXED);
  }

  return p;
}

// Global per-tick accounting and dynamic aging hook called once per tick on
// hart 0 AFTER tickslock has been released.
void
schedx_tick(void)
{
  struct proc *p;
  int policy = __atomic_load_n(&schedx_cfg.policy, __ATOMIC_ACQUIRE);
  int aging_on = __atomic_load_n(&schedx_cfg.aging_enabled, __ATOMIC_RELAXED);
  int aging_int = __atomic_load_n(&schedx_cfg.aging_interval, __ATOMIC_RELAXED);
  int do_aging = (policy == SCHED_PRIORITY && aging_on && aging_int > 0);

  // Per-CPU busy/idle tick accounting (online CPUs only).
  for (int i = 0; i < NCPU; i++) {
    if (!__atomic_load_n(&cpus[i].online, __ATOMIC_ACQUIRE))
      continue;
    if (__atomic_load_n(&cpus[i].proc, __ATOMIC_RELAXED) != 0)
      cpus[i].busy_ticks++;
    else
      cpus[i].idle_ticks++;
  }

  // Per-process state tick accounting and priority aging.
  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    switch (p->state) {
    case RUNNING:
      p->rtime++;
      if (p->cpu_limit > 0 && p->rtime >= p->cpu_limit && p != initproc) {
        p->limit_killed = LIMIT_CPU;
        p->killed = 1;
      }
      break;
    case RUNNABLE:
      p->wtime++;
      if (do_aging) {
        if (p->wait_since_run < 0xffffffffU)
          p->wait_since_run++;
        if (p->wait_since_run >= (uint)aging_int) {
          p->wait_since_run = 0;
          if (p->eff_prio > PRIO_MIN)
            p->eff_prio--;
        }
      }
      break;
    case SLEEPING:
      p->stime++;
      break;
    default:
      break;
    }
    release(&p->lock);
  }
  // Periodic MLFQ priority boost to prevent starvation of lower queues.
  if (policy == SCHED_MLFQ) {
    int boost_ticks =
        __atomic_load_n(&schedx_cfg.mlfq_boost_ticks, __ATOMIC_RELAXED);
    if (boost_ticks > 0 &&
        __atomic_add_fetch(&mlfq_boost_counter, 1, __ATOMIC_RELAXED) >=
            (uint)boost_ticks) {
      __atomic_store_n(&mlfq_boost_counter, 0, __ATOMIC_RELAXED);
      for (p = proc; p < &proc[NPROC]; p++) {
        acquire(&p->lock);
        if (p->state != UNUSED) {
          p->mlfq_level = 0;
          // If p is currently RUNNING, usertrap()/kerneltrap() is about to
          // call schedx_on_timer_tick(p) for the pre-boost tick; start at -1
          // so that tick does not immediately demote p out of Q0.
          p->mlfq_level_ticks = (p->state == RUNNING) ? -1 : 0;
          p->slice_ticks = 0;
          p->mlfq_seq = schedx_alloc_seq();
        }
        release(&p->lock);
      }
    }
  }
}

// Check whether a candidate user virtual address-space size fits within
// p->mem_limit. Uses lock-free atomic load so it is safe to call from
// vmfault()/copyout() without nesting spinlocks.
// Returns 0 if allowed, -1 if it exceeds the limit.
int
schedx_check_mem_limit(struct proc *p, uint64 new_sz)
{
  uint64 limit = __atomic_load_n(&p->mem_limit, __ATOMIC_ACQUIRE);

  if (limit > 0 && new_sz > limit)
    return -1;
  return 0;
}

// All four SchedX scheduling policies are now supported.
static int
schedx_policy_supported(int policy)
{
  return policy >= SCHED_RR && policy <= SCHED_MAX;
}

// Runtime policy selection and parameter update (SYS_setsched).
// Preserves all historical process/CPU accounting fields.
int
schedx_set_policy(int policy, int param)
{
  struct proc *p;

  if (policy < 0 || policy > SCHED_MAX)
    return -1;
  if (!schedx_policy_supported(policy))
    return -1;

  if (policy == SCHED_RR) {
    if (param != 0 && (param < RR_QUANTUM_MIN || param > RR_QUANTUM_MAX))
      return -1;
  } else if (policy == SCHED_FCFS) {
    if (param != 0)
      return -1;
  } else if (policy == SCHED_PRIORITY) {
    // param > 0: enable aging with interval=param; param == -1: disable aging;
    // param == 0: keep current aging configuration.
    if (param != 0 && param != -1 &&
        (param < AGING_INTERVAL_MIN || param > AGING_INTERVAL_MAX))
      return -1;
  } else if (policy == SCHED_MLFQ) {
    // param > 0: set periodic boost interval; param == 0: keep current.
    if (param != 0 && (param < MLFQ_BOOST_MIN || param > MLFQ_BOOST_MAX))
      return -1;
  }

  // Update parameters BEFORE publishing the new policy with __ATOMIC_RELEASE
  // so concurrent CPUs loading policy with __ATOMIC_ACQUIRE never observe
  // partially updated policy parameters.
  acquire(&schedx_lock);
  if (policy == SCHED_RR && param > 0) {
    __atomic_store_n(&schedx_cfg.rr_quantum, param, __ATOMIC_RELAXED);
  } else if (policy == SCHED_PRIORITY) {
    if (param == -1) {
      __atomic_store_n(&schedx_cfg.aging_enabled, 0, __ATOMIC_RELAXED);
    } else if (param > 0) {
      __atomic_store_n(&schedx_cfg.aging_enabled, 1, __ATOMIC_RELAXED);
      __atomic_store_n(&schedx_cfg.aging_interval, param, __ATOMIC_RELAXED);
    }
  } else if (policy == SCHED_MLFQ && param > 0) {
    __atomic_store_n(&schedx_cfg.mlfq_boost_ticks, param, __ATOMIC_RELAXED);
  }
  __atomic_store_n(&mlfq_boost_counter, 0, __ATOMIC_RELAXED);
  __atomic_store_n(&schedx_cfg.policy, policy, __ATOMIC_RELEASE);
  release(&schedx_lock);

  // Normalize transient scheduling state only; never reset historical metrics.
  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED) {
      p->slice_ticks = 0;
      p->wait_since_run = 0;
      p->eff_prio = p->base_prio;
      if (policy == SCHED_MLFQ) {
        p->mlfq_level = 0;
        p->mlfq_level_ticks = 0;
        p->mlfq_seq = schedx_alloc_seq();
      }
    }
    release(&p->lock);
  }

  return 0;
}

// Copy scheduler configuration and CPU utilization stats to user space.
int
schedx_get_stats(uint64 user_addr)
{
  struct proc *p = myproc();
  struct sched_stats st;

  if (user_addr == 0)
    return -1;

  acquire(&schedx_lock);
  st.cfg = schedx_cfg;
  release(&schedx_lock);

  st.total_ticks = schedx_now_ticks();
  st.ncpus = 0;
  for (int i = 0; i < NCPU; i++) {
    if (__atomic_load_n(&cpus[i].online, __ATOMIC_ACQUIRE))
      st.ncpus++;
    st.cpu_busy_ticks[i] = cpus[i].busy_ticks;
    st.cpu_idle_ticks[i] = cpus[i].idle_ticks;
  }
  st.total_ctx_switches = __atomic_load_n(&total_ctx_switches, __ATOMIC_RELAXED);

  if (copyout(p->pagetable, p->sz, user_addr, (char *)&st, sizeof(st)) < 0)
    return -1;
  return 0;
}

// Set base priority for target pid (0 = caller). Returns old base_prio or -1.
int
schedx_set_priority(int pid, int prio)
{
  struct proc *p;
  struct proc *cur = myproc();

  if (prio < PRIO_MIN || prio > PRIO_MAX || pid < 0)
    return -1;
  if (pid == 0)
    pid = cur->pid;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      int old = p->base_prio;
      p->base_prio = prio;
      p->eff_prio = prio;
      p->wait_since_run = 0;
      release(&p->lock);
      return old;
    }
    release(&p->lock);
  }
  return -1;
}

// Get effective priority for target pid (0 = caller). Returns 0..31 or -1.
int
schedx_get_priority(int pid)
{
  struct proc *p;
  struct proc *cur = myproc();

  if (pid < 0)
    return -1;
  if (pid == 0)
    pid = cur->pid;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      int prio = p->eff_prio;
      release(&p->lock);
      return prio;
    }
    release(&p->lock);
  }
  return -1;
}

// Snapshot up to max active processes into user space (SYS_getprocinfo).
// Releases all spinlocks before calling copyout().
int
schedx_get_procinfo(uint64 user_addr, int max)
{
  struct proc *cur = myproc();
  struct proc *p;
  struct proc_info info;
  int count = 0;

  if (user_addr == 0 || max <= 0)
    return -1;
  if (max > NPROC)
    max = NPROC;

  for (p = proc; p < &proc[NPROC] && count < max; p++) {
    int active = 0;

    acquire(&wait_lock);
    acquire(&p->lock);
    if (p->state != UNUSED) {
      active = 1;
      info.pid = p->pid;
      info.ppid = p->parent ? p->parent->pid : 0;
      info.state = p->state;
      safestrcpy(info.name, p->name, sizeof(info.name));
      info.base_prio = p->base_prio;
      info.eff_prio = p->eff_prio;
      info.mlfq_level = p->mlfq_level;
      info.ctime = p->ctime;
      info.first_run_tick = p->first_run_tick;
      info.etime = p->etime;
      info.rtime = p->rtime;
      info.wtime = p->wtime;
      info.stime = p->stime;
      info.ctx_switches = p->ctx_switches;
      info.sz = p->sz;
      info.cpu_limit = p->cpu_limit;
      info.mem_limit = p->mem_limit;
    }
    release(&p->lock);
    release(&wait_lock);

    if (active) {
      uint64 off = (uint64)count * sizeof(info);
      if (user_addr + off < user_addr)
        return -1;
      uint64 dst = user_addr + off;
      if (copyout(cur->pagetable, cur->sz, dst, (char *)&info, sizeof(info)) < 0)
        return -1;
      count++;
    }
  }

  return count;
}

// Set per-process CPU tick limit (0 = unlimited). Rejects initproc.
int
schedx_set_cpu_limit(int pid, uint max_ticks)
{
  struct proc *p;
  struct proc *cur = myproc();

  if (pid < 0)
    return -1;
  if (pid == 0)
    pid = cur->pid;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      if (p == initproc) {
        release(&p->lock);
        return -1;
      }
      p->cpu_limit = max_ticks;
      if (max_ticks > 0 && p->rtime >= max_ticks) {
        p->limit_killed = LIMIT_CPU;
        p->killed = 1;
        if (p->state == SLEEPING) {
          schedx_on_wakeup(p);
          p->state = RUNNABLE;
        }
      }
      release(&p->lock);
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}

// Set per-process memory cap in bytes (0 = unlimited). Rejects initproc,
// values above TRAPFRAME, and caps smaller than the process's current sz.
int
schedx_set_mem_limit(int pid, uint64 max_bytes)
{
  struct proc *p;
  struct proc *cur = myproc();

  if (max_bytes > TRAPFRAME || pid < 0)
    return -1;
  if (pid == 0)
    pid = cur->pid;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      if (p == initproc) {
        release(&p->lock);
        return -1;
      }
      if (max_bytes > 0 && max_bytes < p->sz) {
        release(&p->lock);
        return -1;
      }
      __atomic_store_n(&p->mem_limit, max_bytes, __ATOMIC_RELEASE);
      release(&p->lock);
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}
