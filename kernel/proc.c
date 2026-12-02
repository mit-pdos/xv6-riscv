#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "pinfo.h"
#include "defs.h"

struct cpu cpus[NCPU];

struct proc proc[NPROC];

struct proc *initproc;

int nextpid = 1;
struct spinlock pid_lock;

extern void forkret(void);
static void freeproc(struct proc *p);

extern char trampoline[]; // trampoline.S

// helps ensure that wakeups of wait()ing
// parents are not lost. helps obey the
// memory model when using p->parent.
// must be acquired before any p->lock.
struct spinlock wait_lock;

#ifdef SCHEDULER_MLFQ
static uint64 mlfq_ticks;
static uint64 entry_order;

// Caller holds p->lock. Wakeup can already hold tickslock, so do not take it here.
static void
record_queue_entry(struct proc *p)
{
  p->queue_entry_tick = __atomic_load_n(&mlfq_ticks, __ATOMIC_RELAXED);
  p->queue_entry_order = __atomic_add_fetch(&entry_order, 1, __ATOMIC_RELAXED);
}
#endif

// Called with p->lock on each transition into a ready queue.
static void
make_runnable(struct proc *p)
{
#ifdef SCHEDULER_MLFQ
  record_queue_entry(p);
#endif
  p->state = RUNNABLE;
}

// Allocate a page for each process's kernel stack.
// Map it high in memory, followed by an invalid
// guard page.
void
proc_mapstacks(pagetable_t kpgtbl)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    char *pa = kalloc();
    if (pa == 0)
      panic("kalloc");
    uint64 va = KSTACK((int)(p - proc));
    kvmmap(kpgtbl, va, (uint64)pa, PGSIZE, PTE_R | PTE_W);
  }
}

// initialize the proc table.
void
procinit(void)
{
  struct proc *p;

  initlock(&pid_lock, "nextpid");
  initlock(&wait_lock, "wait_lock");
  for (p = proc; p < &proc[NPROC]; p++) {
    initlock(&p->lock, "proc");
    p->state = UNUSED;
    p->kstack = KSTACK((int)(p - proc));
  }
}

// Must be called with interrupts disabled,
// to prevent race with process being moved
// to a different CPU.
int
cpuid()
{
  int id = r_tp();
  return id;
}

// Return this CPU's cpu struct.
// Interrupts must be disabled.
struct cpu *
mycpu(void)
{
  int id = cpuid();
  struct cpu *c = &cpus[id];
  return c;
}

// Return the current struct proc *, or zero if none.
struct proc *
myproc(void)
{
  push_off();
  struct cpu *c = mycpu();
  struct proc *p = c->proc;
  pop_off();
  return p;
}

int
allocpid()
{
  int pid;

  acquire(&pid_lock);
  pid = nextpid;
  nextpid = nextpid + 1;
  release(&pid_lock);

  return pid;
}

// Look in the process table for an UNUSED proc.
// If found, initialize state required to run in the kernel,
// and return with p->lock held.
// If there are no free procs, or a memory allocation fails, return 0.
static struct proc *
allocproc(void)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == UNUSED) {
      goto found;
    } else {
      release(&p->lock);
    }
  }
  return 0;

found:
  p->pid = allocpid();
  p->state = USED;
  p->queue_level = 3;
  p->quantum_ticks = 0;
  p->wait_ticks = 0;
  p->burst_time = 2;
  p->confidence = 50;

  // Allocate a trapframe page.
  if ((p->trapframe = (struct trapframe *)kalloc()) == 0) {
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  // An empty user page table.
  p->pagetable = proc_pagetable(p);
  if (p->pagetable == 0) {
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  // Set up new context to start executing at forkret,
  // which returns to user space.
  memset(&p->context, 0, sizeof(p->context));
  p->context.ra = (uint64)forkret;
  p->context.sp = p->kstack + PGSIZE;

  return p;
}

// free a proc structure and the data hanging from it,
// including user pages.
// p->lock must be held.
static void
freeproc(struct proc *p)
{
  if (p->trapframe)
    kfree((void *)p->trapframe);
  p->trapframe = 0;
  if (p->pagetable)
    proc_freepagetable(p->pagetable, p->sz);
  p->pagetable = 0;
  p->sz = 0;
  p->pid = 0;
  p->name[0] = 0;
  p->chan = 0;
  p->killed = 0;
  p->xstate = 0;
  p->state = UNUSED;
}

// Create a user page table for a given process, with no user memory,
// but with trampoline and trapframe pages.
pagetable_t
proc_pagetable(struct proc *p)
{
  pagetable_t pagetable;

  // An empty page table.
  pagetable = uvmcreate();
  if (pagetable == 0)
    return 0;

  // map the trampoline code (for system call return)
  // at the highest user virtual address.
  // only the supervisor uses it, on the way
  // to/from user space, so not PTE_U.
  if (mappages(pagetable, TRAMPOLINE, PGSIZE, (uint64)trampoline,
               PTE_R | PTE_X) < 0) {
    uvmfree(pagetable, 0);
    return 0;
  }

  // map the trapframe page just below the trampoline page, for
  // trampoline.S.
  if (mappages(pagetable, TRAPFRAME, PGSIZE, (uint64)(p->trapframe),
               PTE_R | PTE_W) < 0) {
    uvmunmap(pagetable, TRAMPOLINE, 1, 0);
    uvmfree(pagetable, 0);
    return 0;
  }

  return pagetable;
}

// Free a process's page table, and free the
// physical memory it refers to.
void
proc_freepagetable(pagetable_t pagetable, uint64 sz)
{
  uvmunmap(pagetable, TRAMPOLINE, 1, 0);
  uvmunmap(pagetable, TRAPFRAME, 1, 0);
  uvmfree(pagetable, sz);
}

// Set up first user process.
void
userinit(void)
{
  struct proc *p;

  p = allocproc();
  initproc = p;
  p->queue_level = 1;

  p->cwd = namei("/");

  make_runnable(p);

  release(&p->lock);
}

// Grow or shrink user memory by n bytes.
// Return 0 on success, -1 on failure.
int
growproc(int n)
{
  uint64 sz;
  struct proc *p = myproc();

  sz = p->sz;
  if (n > 0) {
    if (sz + n > TRAPFRAME) {
      return -1;
    }
    if ((sz = uvmalloc(p->pagetable, sz, sz + n, PTE_W)) == 0) {
      return -1;
    }
  } else if (n < 0) {
    sz = uvmdealloc(p->pagetable, sz, sz + n);
  }
  acquire(&p->lock);
  p->sz = sz;
  release(&p->lock);
  return 0;
}

// Create a new process, copying the parent.
// Sets up child kernel stack to return as if from fork() system call.
int
kfork(void)
{
  int i, pid;
  struct proc *np;
  struct proc *p = myproc();

  // Allocate process.
  if ((np = allocproc()) == 0) {
    return -1;
  }

  // Copy user memory from parent to child.
  if (uvmcopy(p->pagetable, np->pagetable, p->sz) < 0) {
    freeproc(np);
    release(&np->lock);
    return -1;
  }
  np->sz = p->sz;

  // copy saved user registers.
  *(np->trapframe) = *(p->trapframe);

  // Cause fork to return 0 in the child.
  np->trapframe->a0 = 0;

  // increment reference counts on open file descriptors.
  for (i = 0; i < NOFILE; i++)
    if (p->ofile[i])
      np->ofile[i] = filedup(p->ofile[i]);
  np->cwd = idup(p->cwd);

  safestrcpy(np->name, p->name, sizeof(p->name));

#ifdef RR_TEST
  // Put only the test driver's children in queue 1 to exercise RR before aging.
  if (strncmp(p->name, "rrtest", sizeof("rrtest")) == 0)
    np->queue_level = 1;
#endif

  pid = np->pid;

  release(&np->lock);

  acquire(&wait_lock);
  np->parent = p;
  release(&wait_lock);

  acquire(&np->lock);
  make_runnable(np);
  release(&np->lock);

  return pid;
}

// Pass p's abandoned children to init.
// Caller must hold wait_lock.
void
reparent(struct proc *p)
{
  struct proc *pp;

  for (pp = proc; pp < &proc[NPROC]; pp++) {
    if (pp->parent == p) {
      pp->parent = initproc;
      wakeup(initproc);
    }
  }
}

// Exit the current process.  Does not return.
// An exited process remains in the zombie state
// until its parent calls wait().
void
kexit(int status)
{
  struct proc *p = myproc();

  if (p == initproc)
    panic("init exiting");

  // Close all open files.
  for (int fd = 0; fd < NOFILE; fd++) {
    if (p->ofile[fd]) {
      struct file *f = p->ofile[fd];
      fileclose(f);
      p->ofile[fd] = 0;
    }
  }

  begin_op();
  iput(p->cwd);
  end_op();
  p->cwd = 0;

  acquire(&wait_lock);

  // Give any children to init.
  reparent(p);

  // Parent might be sleeping in wait().
  wakeup(p->parent);

  acquire(&p->lock);

  p->xstate = status;
  p->state = ZOMBIE;

  release(&wait_lock);

  // Jump into the scheduler, never to return.
  sched();
  panic("zombie exit");
}

// Wait for a child process to exit and return its pid.
// Return -1 if this process has no children.
int
kwait(uint64 addr)
{
  struct proc *pp;
  int havekids, pid;
  struct proc *p = myproc();

  acquire(&wait_lock);

  for (;;) {
    // Scan through table looking for exited children.
    havekids = 0;
    for (pp = proc; pp < &proc[NPROC]; pp++) {
      if (pp->parent == p) {
        // make sure the child isn't still in exit() or swtch().
        acquire(&pp->lock);

        havekids = 1;
        if (pp->state == ZOMBIE) {
          // Found one.
          pid = pp->pid;
          if (addr != 0 &&
              copyout(p->pagetable, p->sz, addr, (char *)&pp->xstate,
                      sizeof(pp->xstate)) < 0) {
            release(&pp->lock);
            release(&wait_lock);
            return -1;
          }
          pp->parent = 0;
          freeproc(pp);
          release(&pp->lock);
          release(&wait_lock);
          return pid;
        }
        release(&pp->lock);
      }
    }

    // No point waiting if we don't have any children.
    if (!havekids || killed(p)) {
      release(&wait_lock);
      return -1;
    }

    // Wait for a child to exit.
    sleep_prepare(p); //DOC: wait-sleep
    release(&wait_lock);
    sleep();
    acquire(&wait_lock);
  }
}

// Caller holds p->lock across the switch.
static void
runproc(struct cpu *c, struct proc *p)
{
  // Switch to chosen process.  It is the process's job
  // to release its lock and then reacquire it
  // before jumping back to us.
  p->state = RUNNING;
  c->proc = p;
  swtch(&c->context, &p->context);

  // Don't re-enable interrupts on release.
  mycpu()->intena = 0;

  // Process is done running for now.
  // It should have changed its p->state before coming back.
  c->proc = 0;
}

#ifdef SCHEDULER_MLFQ
void
mlfq_age(void)
{
  __atomic_add_fetch(&mlfq_ticks, 1, __ATOMIC_RELAXED);
  for (struct proc *p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->queue_level > 1 &&
        ++p->wait_ticks >= MLFQ_AGING_TICKS) {
#ifdef MLFQ_TEST
      if (strncmp(p->name, "agelive", sizeof("agelive")) == 0)
        printk("agelive: promotion pid=%d tick=%u wait=%u %d->%d\n",
               p->pid, ticks, p->wait_ticks, p->queue_level,
               p->queue_level - 1);
#endif
      p->queue_level--;
      record_queue_entry(p);
      p->wait_ticks = 0;
    }
    release(&p->lock);
  }
}

// Per-CPU LCG: unsigned 32-bit overflow provides modulus 2^32.
static uint
sjf_roll(uint *seed)
{
  *seed = 1664525U * *seed + 1013904223U;
  return (*seed >> 16) % 100;
}

static struct proc *
pick_sjf(uint *seed)
{
  struct {
    struct proc *p;
    int pid;
    int burst;
  } candidates[NPROC];
  int count = 0;

  for (struct proc *p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->queue_level == 2) {
      int i = count++;
      while (i > 0 &&
             (candidates[i - 1].burst > p->burst_time ||
              (candidates[i - 1].burst == p->burst_time &&
               candidates[i - 1].pid > p->pid))) {
        candidates[i] = candidates[i - 1];
        i--;
      }
      candidates[i].p = p;
      candidates[i].pid = p->pid;
      candidates[i].burst = p->burst_time;
    }
    release(&p->lock);
  }

  // Another CPU may have dispatched a candidate since the snapshot.
  struct proc *fallback = 0;
  int fallback_pid = 0;
  for (int i = 0; i < count; i++) {
    struct proc *p = candidates[i].p;
    acquire(&p->lock);
    if (p->pid == candidates[i].pid && p->state == RUNNABLE &&
        p->queue_level == 2) {
      if (i == count - 1 || sjf_roll(seed) <= (uint)p->confidence)
        return p;
      fallback = p;
      fallback_pid = p->pid;
    }
    release(&p->lock);
  }
  if (fallback) {
    acquire(&fallback->lock);
    if (fallback->pid == fallback_pid && fallback->state == RUNNABLE &&
        fallback->queue_level == 2)
      return fallback;
    release(&fallback->lock);
  }
  return 0;
}

// Scan one lock at a time, then confirm the winning queue entry is still ready.
static struct proc *
pick_fcfs(void)
{
  struct proc *first = 0;
  uint64 tick = 0, order = 0;

  for (struct proc *p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->queue_level == 3 &&
        (first == 0 || p->queue_entry_tick < tick ||
         (p->queue_entry_tick == tick && p->queue_entry_order < order))) {
      first = p;
      tick = p->queue_entry_tick;
      order = p->queue_entry_order;
    }
    release(&p->lock);
  }

  if (first) {
    acquire(&first->lock);
    if (first->state == RUNNABLE && first->queue_level == 3 &&
        first->queue_entry_order == order)
      return first;
    release(&first->lock);
  }
  return 0;
}

#ifdef MLFQ_TEST
static void
check_sjf(uint seed, struct proc *expected)
{
  struct proc *selected = pick_sjf(&seed);
  if (selected) {
    if (!holding(&selected->lock))
      panic("MLFQ selftest: SJF returned an unlocked process");
    release(&selected->lock);
  }
  if (selected != expected)
    panic("MLFQ selftest: unexpected SJF selection");
}

// Run before userinit and before the other harts start scheduling.
void
mlfq_selftest(void)
{
  struct proc *longest = &proc[0];
  struct proc *shortest = &proc[1];
  struct proc *sleeper = &proc[2];

  check_sjf(1, 0);
  longest->pid = 1;
  longest->state = RUNNABLE;
  longest->queue_level = 2;
  longest->burst_time = 9;
  longest->confidence = 0;
  shortest->pid = 2;
  shortest->state = RUNNABLE;
  shortest->queue_level = 2;
  shortest->burst_time = 2;
  shortest->confidence = 100;
  sleeper->state = SLEEPING;
  sleeper->queue_level = 2;
  sleeper->burst_time = 1;
  sleeper->confidence = 100;

  check_sjf(1, shortest);
  // Seed 1 rolls 96, so the shorter job is skipped at confidence 50.
  shortest->confidence = 50;
  check_sjf(1, longest);
  printk("MLFQ selftest: SJF PASS\n");

  shortest->queue_level = 3;
  for (int level = 3; level > 1; level--) {
    for (int tick = 1; tick < MLFQ_AGING_TICKS; tick++)
      mlfq_age();
    if (shortest->queue_level != level ||
        shortest->wait_ticks != MLFQ_AGING_TICKS - 1 ||
        sleeper->queue_level != 2 || sleeper->wait_ticks != 0)
      panic("MLFQ selftest: aging before threshold");
    mlfq_age();
    if (shortest->queue_level != level - 1 || shortest->wait_ticks != 0)
      panic("MLFQ selftest: aging at threshold");
  }
  printk("MLFQ selftest: aging PASS (3->2->1)\n");

  for (struct proc *p = longest; p <= sleeper; p++) {
    p->pid = 0;
    p->queue_level = 0;
    p->wait_ticks = 0;
    p->burst_time = 0;
    p->confidence = 0;
    p->state = UNUSED;
  }
}
#endif

// Find a runnable process at this level, starting after the last selection.
// Return with its lock held so another CPU cannot dispatch it as well.
static struct proc *
pick_rr(int level, int *next)
{
  for (int i = 0; i < NPROC; i++) {
    int slot = (*next + i) % NPROC;
    struct proc *p = &proc[slot];
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->queue_level == level) {
      *next = (slot + 1) % NPROC;
      return p;
    }
    release(&p->lock);
  }
  return 0;
}
#endif

// Per-CPU process scheduler.
// Each CPU calls scheduler() after setting itself up.
// Scheduler never returns.  It loops, doing:
//  - choose a process to run.
//  - swtch to start running that process.
//  - eventually that process transfers control
//    via swtch back to the scheduler.
void
scheduler(void)
{
  struct proc *p;
  struct cpu *c = mycpu();

#ifdef SCHEDULER_MLFQ
  int next_rr = 0;
  uint sjf_seed = (uint)cpuid() + 1;
#endif
  c->proc = 0;
  for (;;) {
    // The most recent process to run may have had interrupts
    // turned off; enable them to avoid a deadlock if all
    // processes are waiting. Then turn them back off
    // to avoid a possible race between an interrupt
    // and wfi.
    intr_on();
    intr_off();

#ifdef SCHEDULER_MLFQ
    p = pick_rr(1, &next_rr);
    if (p == 0)
      p = pick_sjf(&sjf_seed);
    if (p == 0)
      p = pick_fcfs();
    if (p) {
      p->quantum_ticks = 0;
      p->wait_ticks = 0;
      runproc(c, p);
      release(&p->lock);
      continue;
    }
    asm volatile("wfi");
#else
    int found = 0;
    for (p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);
      if (p->state == RUNNABLE) {
        runproc(c, p);
        found = 1;
      }
      release(&p->lock);
    }
    if (found == 0) {
      // nothing to run; stop running on this core until an interrupt.
      asm volatile("wfi");
    }
#endif
  }
}

// Switch to scheduler.  Must hold only p->lock
// and have changed proc->state. Saves and restores
// intena because intena is a property of this
// kernel thread, not this CPU. It should
// be proc->intena and proc->noff, but that would
// break in the few places where a lock is held but
// there's no process.
void
sched(void)
{
  int intena;
  struct proc *p = myproc();

  if (!holding(&p->lock))
    panic("sched p->lock");
  if (mycpu()->noff != 1)
    panic("sched locks");
  if (p->state == RUNNING)
    panic("sched RUNNING");
  if (intr_get())
    panic("sched interruptible");

  intena = mycpu()->intena;
  swtch(&p->context, &mycpu()->context);
  mycpu()->intena = intena;
}

// Give up the CPU for one scheduling round.
void
yield(void)
{
  struct proc *p = myproc();
  acquire(&p->lock);
  make_runnable(p);
  sched();
  release(&p->lock);
}

// A fork child's very first scheduling by scheduler()
// will swtch to forkret.
void
forkret(void)
{
  extern char userret[];
  static int first = 1;
  struct proc *p = myproc();

  // Still holding p->lock from scheduler.
  release(&p->lock);

  if (first) {
    first = 0;

    // File system initialization must be run in the context of a
    // regular process (e.g., because it calls sleep), and thus cannot
    // be run from main().
    fsinit(ROOTDEV);

    // We can invoke kexec() now that file system is initialized.
    // Put the return value (argc) of kexec into a0.
    p->trapframe->a0 = kexec("/init", (char *[]){"/init", 0});
    if (p->trapframe->a0 == -1) {
      panic("exec");
    }
  }

  // return to user space, mimicing usertrap()'s return.
  prepare_return();
  uint64 satp = MAKE_SATP(p->pagetable);
  uint64 trampoline_userret = TRAMPOLINE + (userret - trampoline);
  ((void (*)(uint64))trampoline_userret)(satp);
}

// Register current process as waiting for wakeups on chan.
void
sleep_prepare(void *chan)
{
  struct proc *p = myproc();

  acquire(&p->lock);
  if (chan == 0)
    panic("sleep_prepare: zero chan");
  p->chan = chan;
  release(&p->lock);
}

// Put the thread to sleep.  Assumes sleep_prepare() was called before.
// If the channel registered by sleep_prepare() has been woken up in
// the meantime, do not go to sleep, and instead return immediately.
void
sleep(void)
{
  struct proc *p = myproc();

  acquire(&p->lock);
  if (p->chan != 0) {
    p->state = SLEEPING;
    sched();
  }
  release(&p->lock);
}

// Wake up all processes sleeping on channel chan.
void
wakeup(void *chan)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->chan == chan) {
      // If the process is waiting for wakeups on this channel,
      // signal that the wakeup happened by clearing p->chan.
      p->chan = 0;

      // If this waiting process has gotten so far as to actually
      // go to sleep, also set it back to RUNNING.
      if (p->state == SLEEPING) {
        make_runnable(p);
      }
    }
    release(&p->lock);
  }
}

// Kill the process with the given pid.
// The victim won't exit until it tries to return
// to user space (see usertrap() in trap.c).
int
kkill(int pid)
{
  struct proc *p;

  if (pid == 0)
    return -1;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->pid == pid) {
      p->killed = 1;
      if (p->state == SLEEPING) {
        // Wake process from sleep().
        make_runnable(p);
      }
      release(&p->lock);
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}

void
setkilled(struct proc *p)
{
  acquire(&p->lock);
  p->killed = 1;
  release(&p->lock);
}

int
killed(struct proc *p)
{
  int k;

  acquire(&p->lock);
  k = p->killed;
  release(&p->lock);
  return k;
}

// Copy to either a user address, or kernel address,
// depending on usr_dst.
// Returns 0 on success, -1 on error.
int
either_copyout(int user_dst, uint64 dst, void *src, uint64 len)
{
  struct proc *p = myproc();
  if (user_dst) {
    return copyout(p->pagetable, p->sz, dst, src, len);
  } else {
    memmove((char *)dst, src, len);
    return 0;
  }
}

// Copy from either a user address, or kernel address,
// depending on usr_src.
// Returns 0 on success, -1 on error.
int
either_copyin(void *dst, int user_src, uint64 src, uint64 len)
{
  struct proc *p = myproc();
  if (user_src) {
    return copyin(p->pagetable, p->sz, dst, src, len);
  } else {
    memmove(dst, (char *)src, len);
    return 0;
  }
}

// Print a process listing to console.  For debugging.
// Runs when user types ^P on console.
// No lock to avoid wedging a stuck machine further.
void
procdump(void)
{
  static char *states[] = {
    // clang-format off
    [UNUSED]    = "unused",
    [USED]      = "used",
    [SLEEPING]  = "sleep ",
    [RUNNABLE]  = "runble",
    [RUNNING]   = "run   ",
    [ZOMBIE]    = "zombie"
    // clang-format on
  };
  struct proc *p;
  char *state;

  printk("\n");
  for (p = proc; p < &proc[NPROC]; p++) {
    if (p->state == UNUSED)
      continue;
    if (p->state >= 0 && p->state < NELEM(states) && states[p->state])
      state = states[p->state];
    else
      state = "???";
    printk("%d %s %s", p->pid, state, p->name);
    printk("\n");
  }
}

// Collect process records before copying them into the caller's address space.
int
getprocs(uint64 addr, int max)
{
  struct proc *caller = myproc();
  int count = 0;

  if (max == 0)
    return 0;
  if (addr == 0 || max < 0)
    return -1;

  // Keep the snapshot off the small kernel stack.
  _Static_assert(NPROC * sizeof(struct pinfo) <= PGSIZE, "pinfo snapshot too large");
  struct pinfo *records = kalloc();
  if (records == 0)
    return -1;
  memset(records, 0, NPROC * sizeof(*records));

  acquire(&wait_lock);
  for (struct proc *p = proc; p < &proc[NPROC] && count < max; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED) {
      struct pinfo *info = &records[count++];
      info->pid = p->pid;
      info->ppid = p->parent ? p->parent->pid : 0;
      info->state = p->state;
      info->queue_level = p->queue_level;
      info->wait_ticks = p->wait_ticks;
      info->burst_time = p->burst_time;
      info->confidence = p->confidence;
      info->sz = p->sz;
      safestrcpy(info->name, p->name, sizeof(info->name));
    }
    release(&p->lock);
  }
  release(&wait_lock);

  uint64 bytes = count * sizeof(*records);
  if (addr >= caller->sz || bytes > caller->sz - addr ||
      copyout(caller->pagetable, caller->sz, addr, (char *)records, bytes) < 0)
    count = -1;
  kfree(records);
  return count;
}
