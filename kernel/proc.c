#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "pinfo.h"
struct cpu cpus[NCPU];

struct proc proc[NPROC];

struct proc *initproc;

#if defined(CFS)
static uint64 cfs_min_vruntime = 0;
static struct spinlock cfs_lock;
#endif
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

// Linear Congruential Generator: x(n+1) = (a*x(n) + c) mod 2^32
// a = 1664525, c = 1013904223 (Numerical Recipes constants).
// uint is 32 bits, so overflow gives "mod 2^32" automatically.
static uint lcg_state = 12345;
static struct spinlock lcg_lock;

// Returns a pseudo-random number in 0..99.
// (marked unused for now; it will be used by the SJF scheduler)
__attribute__((unused)) static int
lcg_rand(void)
{
  uint x;

  acquire(&lcg_lock);
  lcg_state = lcg_state * 1664525 + 1013904223;
  x = lcg_state;
  release(&lcg_lock);

  // use the high bits: low bits of an LCG with modulus 2^k have short periods
  return (x >> 16) % 100;
}

static const int nice_weights[40] = {
  88761, 71755, 56483, 46273, 36291,
  29154, 23254, 18705, 14949, 11916,
  9548, 7620, 6100, 4904, 3906,
  3121, 2501, 1991, 1586, 1277,
  1024, 820, 655, 526, 423,
  335, 272, 215, 172, 137,
  110, 87, 70, 56, 45,
  36, 29, 23, 18, 15
};

static int
nice_to_weight(int nice)
{
  if (nice < -20 || nice > 19)
    return -1;

  return nice_weights[nice + 20];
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
  initlock(&lcg_lock, "lcg");
  #if defined(CFS)
  initlock(&cfs_lock, "cfs");
  #endif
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
  p->qlevel = 3;
  p->qenter = ticks;
  p->waittime = 0;
  p->burst = DEFAULT_BURST;
  p->confidence = DEFAULT_CONF;
  p->qticks = 0;
  p->nice = 0;
  p->weight = NICE_0_LOAD;
  p->vruntime = 0;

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

  p->cwd = namei("/");

  p->state = RUNNABLE;
  p->qlevel = 1;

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
  p->sz = sz;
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
  // init and its shell start in queue 1 (round robin);
  // all other new processes keep the default queue 3.
  if (p == initproc)
    np->qlevel = 1;
    #if defined(CFS)
  // Inherit CFS attributes from parent.
  np->nice = p->nice;
  np->weight = p->weight;
  np->qticks = 0;

  // Child must not start behind the minimum virtual runtime.
  acquire(&cfs_lock);

  np->vruntime = p->vruntime;
  if (np->vruntime < cfs_min_vruntime)
    np->vruntime = cfs_min_vruntime;

  release(&cfs_lock);
#endif  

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

  pid = np->pid;

  release(&np->lock);

  acquire(&wait_lock);
  np->parent = p;
  release(&wait_lock);

  acquire(&np->lock);
  np->state = RUNNABLE;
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

#if defined(MLFQ)

// ---------------------------------------------------------------
// MLFQ: queue 1 = Round Robin, queue 2 = approximate SJF, queue 3 = FCFS
// ---------------------------------------------------------------

// index (in proc[]) of the last process that ran from queue 1
static int rr_last = 0;

// Run p (chosen earlier, without holding its lock) if it is still
// RUNNABLE and still in queue q. Returns 1 if it ran.
static int
run_proc(struct cpu *c, struct proc *p, int q)
{
  int ran = 0;

  acquire(&p->lock);
  if (p->state == RUNNABLE && p->qlevel == q) {
    p->state = RUNNING;
    p->qticks = 0;     // new turn, new quantum
    p->waittime = 0;   // it got the CPU, so its waiting time restarts
    c->proc = p;
    swtch(&c->context, &p->context);

    // Don't re-enable interrupts on release.
    mycpu()->intena = 0;

    c->proc = 0;
    ran = 1;
  }
  release(&p->lock);
  return ran;
}

// Queue 1: next RUNNABLE process after the last one that ran (circular).
static struct proc *
pick_rr(void)
{
  for (int k = 1; k <= NPROC; k++) {
    int i = (rr_last + k) % NPROC;
    struct proc *p = &proc[i];
    int ok;

    acquire(&p->lock);
    ok = (p->state == RUNNABLE && p->qlevel == 1);
    release(&p->lock);
    if (ok) {
      rr_last = i;
      return p;
    }
  }
  return 0;
}

// Queue 2: approximate SJF.
// Look at RUNNABLE processes in increasing Time Burst order. For each one
// draw r in 0..99; if r <= confidence it is chosen, else go to the next.
// The last candidate is chosen regardless of its confidence.
static struct proc *
pick_sjf(void)
{
  struct proc *cand[NPROC];
  int bur[NPROC], conf[NPROC];
  struct proc *p;
  int n = 0;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->qlevel == 2) {
      cand[n] = p;
      bur[n] = p->burst;
      conf[n] = p->confidence;
      n++;
    }
    release(&p->lock);
  }
  if (n == 0)
    return 0;

  // insertion sort by burst, ascending (stable: ties keep table order)
  for (int i = 1; i < n; i++) {
    struct proc *tp = cand[i];
    int tb = bur[i], tc = conf[i];
    int j = i - 1;
    while (j >= 0 && bur[j] > tb) {
      cand[j + 1] = cand[j];
      bur[j + 1] = bur[j];
      conf[j + 1] = conf[j];
      j--;
    }
    cand[j + 1] = tp;
    bur[j + 1] = tb;
    conf[j + 1] = tc;
  }

  for (int i = 0; i < n; i++) {
    if (i == n - 1 || lcg_rand() <= conf[i])
      return cand[i];
  }
  return 0;
}

// Queue 3: FCFS = RUNNABLE process with the smallest queue-entry tick.
// Ties are broken by position in the process table.
static struct proc *
pick_fcfs(void)
{
  struct proc *best = 0;
  struct proc *p;
  uint64 best_t = 0;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->qlevel == 3 &&
        (best == 0 || p->qenter < best_t)) {
      best = p;
      best_t = p->qenter;
    }
    release(&p->lock);
  }
  return best;
}

// Aging, called once per tick (by CPU 0, from clockintr).
// A RUNNABLE process in queue 2 or 3 that has waited AGING_LIMIT ticks
// is promoted one queue up; its waiting time restarts and its queue-entry
// time is updated (needed by FCFS).
// waittime is reset to 0 in run_proc() whenever the process gets the CPU.
void
age_procs(void)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->qlevel > 1) {
      p->waittime++;
      if (p->waittime >= AGING_LIMIT) {
        p->qlevel--;
        p->qenter = ticks;
        p->waittime = 0;
      }
    }
    release(&p->lock);
  }
}

// Per-CPU process scheduler (MLFQ).
void
scheduler(void)
{
  struct cpu *c = mycpu();
  struct proc *p;

  c->proc = 0;
  for (;;) {
    // see the comment in the original xv6 scheduler about intr_on/off.
    intr_on();
    intr_off();

    int q = 0;
    if ((p = pick_rr()) != 0)
      q = 1;
    else if ((p = pick_sjf()) != 0)
      q = 2;
    else if ((p = pick_fcfs()) != 0)
      q = 3;

    if (q != 0) {
      run_proc(c, p, q);
    } else {
      // nothing to run; stop running on this core until an interrupt.
      asm volatile("wfi");
    }
  }
}
#elif defined(CFS)

void
scheduler(void)
{
  uint64 min_vruntime;
  struct proc *p;
  struct proc *best;
  struct cpu *c = mycpu();

  c->proc = 0;
  for (;;) {
    intr_on();

    best = 0;
    min_vruntime = ~0ULL;

    // Find the RUNNABLE process with minimum vruntime.
    for (p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);

      if (p->state == RUNNABLE) {

        if (p->vruntime < min_vruntime)
          min_vruntime = p->vruntime;

        if (best == 0 ||
            p->vruntime < best->vruntime ||
            (p->vruntime == best->vruntime && p->pid < best->pid)) {
          best = p;
        }
      }

      release(&p->lock);
    }

    // Update global minimum virtual runtime.
    if (min_vruntime != ~0ULL) {
      acquire(&cfs_lock);

      if (min_vruntime > cfs_min_vruntime)
        cfs_min_vruntime = min_vruntime;

      release(&cfs_lock);
    }

    // Run the selected process.
    if (best != 0) {
      acquire(&best->lock);

      if (best->state == RUNNABLE) {
        best->state = RUNNING;
        c->proc = best;

        swtch(&c->context, &best->context);

        c->proc = 0;
      }

      release(&best->lock);
    }
  }
}
#else  // default round robin: the original xv6 scheduler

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

  c->proc = 0;
  for (;;) {
    // The most recent process to run may have had interrupts
    // turned off; enable them to avoid a deadlock if all
    // processes are waiting. Then turn them back off
    // to avoid a possible race between an interrupt
    // and wfi.
    intr_on();
    intr_off();

    int found = 0;
    for (p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);
      if (p->state == RUNNABLE) {
        // Switch to chosen process.  It is the process's job
        // to release its lock and then reacquire it
        // before jumping back to us.
        p->state = RUNNING;
        p->qticks = 0;
        c->proc = p;
        swtch(&c->context, &p->context);

        // Don't re-enable interrupts on release.
        mycpu()->intena = 0;

        // Process is done running for now.
        // It should have changed its p->state before coming back.
        c->proc = 0;
        found = 1;
      }
      release(&p->lock);
    }
    if (found == 0) {
      // nothing to run; stop running on this core until an interrupt.
      asm volatile("wfi");
    }
  }
}

#endif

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
  p->state = RUNNABLE;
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
	  p->state = RUNNABLE;

      #if defined(CFS)
 	 acquire(&cfs_lock);

 	 if (p->vruntime < cfs_min_vruntime)
   	    p->vruntime = cfs_min_vruntime;

 	 release(&cfs_lock);
      #endif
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
        p->state = RUNNABLE;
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
#if defined(MLFQ)
    printk(" q=%d wait=%d", p->qlevel, p->waittime);
#elif defined(CFS)
    printk(" nice=%d weight=%d vruntime=%ld",
           p->nice, p->weight, p->vruntime);
#endif
    printk("\n");
  }
}

// Copy info about up to max non-UNUSED processes to user address addr.
// Returns the number of entries written, or -1 on error.
int
kgetprocs(uint64 addr, int max)
{
  struct pinfo *tmp;
  struct proc *p;
  int n = 0;

  // one page (4096 bytes) holds NPROC * sizeof(struct pinfo) = 64 * 40 bytes
  tmp = (struct pinfo *)kalloc();
  if(tmp == 0)
    return -1;

  acquire(&wait_lock);
  for(p = proc; p < &proc[NPROC] && n < max; p++){
    acquire(&p->lock);
    if(p->state != UNUSED){
      tmp[n].pid = p->pid;
      tmp[n].ppid = p->parent ? p->parent->pid : 0;
      tmp[n].state = p->state;
      tmp[n].sz = p->sz;
      tmp[n].qlevel = p->qlevel;
      tmp[n].waittime = p->waittime;
      tmp[n].burst = p->burst;
      tmp[n].confidence = p->confidence;
      safestrcpy(tmp[n].name, p->name, sizeof(tmp[n].name));
      n++;
    }
    release(&p->lock);
  }
  release(&wait_lock);

  // copyout may sleep, so no locks are held here.
  struct proc *me = myproc();
  int r = 0;
  if(n > 0 && copyout(me->pagetable, me->sz, addr, (char *)tmp,
                      n * sizeof(struct pinfo)) < 0)
    r = -1;

  kfree(tmp);
  return r < 0 ? -1 : n;
}

// Set the Time Burst and Confidence (SJF) of process pid.
// Returns 0 on success, -1 if the arguments are invalid or pid is not found.
int
ksetsjf(int pid, int burst, int confidence)
{
  struct proc *p;

  if (burst <= 0 || confidence < 0 || confidence > 100)
    return -1;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      p->burst = burst;
      p->confidence = confidence;
      release(&p->lock);
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}
int
ksetnice(int pid, int nice)
{
  struct proc *p;

  // Check valid nice range.
  if (nice < -20 || nice > 19)
    return -1;

  // Find the process with the given PID.
  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);

    if (p->pid == pid && p->state != UNUSED && p->state != ZOMBIE) {
      p->nice = nice;
      p->weight = nice_to_weight(nice);

      release(&p->lock);
      return 0;
    }

    release(&p->lock);
  }

  // Process not found.
  return -1;
}
