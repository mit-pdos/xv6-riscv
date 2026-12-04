#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct cpu cpus[NCPU];

struct proc proc[NPROC];

struct proc *initproc;

int nextpid = 1;
struct spinlock pid_lock;

extern void forkret(void);
static void freeproc(struct proc *p);
#ifdef SCHEDULER_CFS
static void cfs_place_entity(struct proc *p);
#endif
#ifdef SCHEDULER_MLFQ
static struct proc *mlfq_pick_sjf(void);
#endif
extern char trampoline[]; // trampoline.S

// helps ensure that wakeups of wait()ing
// parents are not lost. helps obey the
// memory model when using p->parent.
// must be acquired before any p->lock.
struct spinlock wait_lock;

#ifdef SCHEDULER_CFS
static uint64 min_vruntime = 0;
static struct spinlock cfs_min_lock;
#endif

#ifdef SCHEDULER_MLFQ
static uint64 lcg_state = 12345;
static struct spinlock lcg_lock;
static int rr_last_index = 0;
static struct spinlock rr_lock;
#endif

#define NICE_MIN (-20)
#define NICE_MAX 19
#define NICE_DEFAULT 0
#define VRUNTIME_SCALE 1000
#define SCHED_LATENCY 12
#define MIN_GRAN 2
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

int nice_to_weight(int nice){
  if(nice<NICE_MIN || nice>NICE_MAX)
    return -1;
  return nice_weights[nice-NICE_MIN];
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
  #ifdef SCHEDULER_CFS
  initlock(&cfs_min_lock, "cfs_min");
  #endif
  #ifdef SCHEDULER_MLFQ
  initlock(&lcg_lock, "lcg");
  initlock(&rr_lock, "rr");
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
  // MLFQ init
  p->queue = 2;
  p->queue_enter = ticks;
  p->wait_time = 0;
  p->confidence = 50;
  p->burst_time = 2;
  p->rr_ticks = 0;

  // Initialize CFS fields

  #ifdef SCHEDULER_CFS
  p->nice = 0;
  p->weight = 1024;
  p->vruntime = 0;
  p->slice = 0;
  p->slice_used = 0;
  #endif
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

  #ifdef SCHEDULER_CFS
  p->nice = 0;
  p->weight = 1024;
  p->vruntime = 0;
  #endif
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
  #ifdef SCHEDULER_CFS
  cfs_place_entity(p);
  #endif
  p->state = RUNNABLE;
  p->queue = 0;  // init in Q0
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
  if (strncmp(np->name, "sh", 2) == 0)
    np->queue = 0;
  pid = np->pid;

  release(&np->lock);

  acquire(&wait_lock);
  np->parent = p;
  release(&wait_lock);

  acquire(&np->lock);
  #ifdef SCHEDULER_CFS
  cfs_place_entity(np);
  #endif
  #ifdef SCHEDULER_MLFQ
  np->queue_enter = ticks;
  #endif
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

// Per-CPU process scheduler.
// Each CPU calls scheduler() after setting itself up.
// Scheduler never returns.  It loops, doing:
//  - choose a process to run.
//  - swtch to start running that process.
//  - eventually that process transfers control
//    via swtch back to the scheduler.
#ifdef SCHEDULER_CFS
static struct proc *cfs_pick_next(void)
{
  struct proc *p;
  struct proc *best = 0;

  for(p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);

    if (p->state == RUNNABLE) {
      if (best == 0 ||
          p->vruntime < best->vruntime ||
          (p->vruntime == best->vruntime && p->pid < best->pid)) {

        if(best != 0)
          release(&best->lock);

        best = p;
        continue;
      }
    }

    release(&p->lock);
  }

  // Return with best->lock held, or NULL if no process is runnable.
  return best;
}
#endif

#ifdef SCHEDULER_CFS
static uint64
cfs_total_weight(void)
{
  struct proc *p;
  uint64 total = 0;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);

    if (p->state == RUNNABLE || p->state == RUNNING)
      total += p->weight;

    release(&p->lock);
  }

  return total;
}
#endif

#ifdef SCHEDULER_CFS
static void
cfs_update_min_vruntime(void)
{
  struct proc *p;
  uint64 current_min = ~0ULL;
  int found = 0;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);

    if (p->state == RUNNABLE || p->state == RUNNING) {
      if (!found || p->vruntime < current_min) {
        current_min = p->vruntime;
        found = 1;
      }
    }

    release(&p->lock);
  }

  if (found) {
    acquire(&cfs_min_lock);

    if (current_min > min_vruntime)
      min_vruntime = current_min;

    release(&cfs_min_lock);
  }
}
#endif

#ifdef SCHEDULER_CFS
int
cfs_tick(void)
{
  struct proc *p = myproc();
  uint64 total_weight;
  uint64 slice;
  int should_yield = 0;

  if (p == 0)
    return 0;


  total_weight = cfs_total_weight();

  if (total_weight == 0)
    return 0;

  acquire(&p->lock);

  if (p->state == RUNNING) {
    if (p->slice == 0) {
      slice = (SCHED_LATENCY * p->weight) / total_weight;

      if (slice < MIN_GRAN)
        slice = MIN_GRAN;

      p->slice = slice;
      p->slice_used = 0;
    }

    p->vruntime += (1024ULL * VRUNTIME_SCALE) / p->weight;
    p->slice_used++;

    if (p->slice_used >= p->slice) {
      p->slice = 0;
      p->slice_used = 0;
      should_yield = 1;
    }
  }
  release(&p->lock);
  cfs_update_min_vruntime();
  return should_yield;
}
#endif

#ifdef SCHEDULER_CFS
static void
cfs_place_entity(struct proc *p)
{
  uint64 min;

  acquire(&cfs_min_lock);
  min = min_vruntime;
  release(&cfs_min_lock);

  if (p->vruntime < min)
    p->vruntime = min;
}
#endif

#ifdef SCHEDULER_MLFQ
uint32
mlfq_random(void)
{
  uint32 r;

  acquire(&lcg_lock);
  lcg_state = lcg_state * 6364136223846793005ULL + 1442695040888963407ULL;
  r = (uint32)((lcg_state >> 33) % 100);
  release(&lcg_lock);

  return r;
}

static struct proc *
mlfq_pick_sjf(void)
{
  struct {
    int pid;
    int burst_time;
    int confidence;
  } snap[NPROC];
  int nsnap = 0;

  for (struct proc *p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->queue == 1) {
      snap[nsnap].pid = p->pid;
      snap[nsnap].burst_time = p->burst_time;
      snap[nsnap].confidence = p->confidence;
      nsnap++;
    }
    release(&p->lock);
  }
  if (nsnap == 0)
    return 0;

  for (int i = 1; i < nsnap; i++) {
    typeof(snap[0]) key = snap[i];
    int j = i - 1;
    while (j >= 0 &&
           (snap[j].burst_time > key.burst_time ||
            (snap[j].burst_time == key.burst_time &&
             snap[j].pid > key.pid))) {
      snap[j + 1] = snap[j];
      j--;
    }
    snap[j + 1] = key;
  }

  for (int i = 0; i < nsnap; i++) {
    struct proc *p = 0;
    for (struct proc *q = proc; q < &proc[NPROC]; q++) {
      acquire(&q->lock);
      if (q->pid == snap[i].pid &&
          q->state == RUNNABLE && q->queue == 1) {
        p = q;
        break;
      }
      release(&q->lock);
    }
    if (p == 0)
      continue;

    if (i == nsnap - 1)
      return p;



    if ((int)mlfq_random() <= snap[i].confidence)
      return p;
    release(&p->lock);
  }
  return 0;
}

void
mlfq_age(void)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE && p->queue > 0) {
      p->wait_time++;
      if (p->wait_time >= AGING_THRESHOLD) {
        p->queue--;
        p->wait_time = 0;
        p->queue_enter = ticks;
      }
    } else if (p->state == RUNNING) {
      p->wait_time = 0;
    }
    release(&p->lock);
  }
}

int
ksetburst(int pid, int burst, int conf)
{
  struct proc *p;

  if (burst < 0 || conf < 0 || conf > 100)
    return -1;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      p->burst_time = burst;
      p->confidence = conf;
      release(&p->lock);
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}
#endif

void
scheduler(void)
{
  struct proc *p;
  struct cpu *c = mycpu();

  c->proc = 0;

  for(;;) {
    // Avoid deadlock by ensuring that interrupts are enabled.
    intr_on();
    intr_off();
#ifdef SCHEDULER_CFS

    p = cfs_pick_next();

    if(p != 0){
      // p->lock is already held by cfs_pick_next()
      p->state = RUNNING;
      c->proc = p;

      swtch(&c->context, &p->context);
      mycpu()->intena = 0;
      // Process is done running for now.
      // It should have changed its state before coming back
      c->proc = 0;

      release(&p->lock);
      cfs_update_min_vruntime();

    } else {
      asm volatile("wfi");
    }

#elif defined(SCHEDULER_MLFQ)

    // MLFQ: Q0=RR, Q1=SJF (approximate), Q2=FCFS
    int found = 0;
    for (int q = 0; q < 3 && !found; q++) {
      struct proc *chosen = 0;

      if (q == 1) {
        chosen = mlfq_pick_sjf(); // returns with lock held, or NULL
        if (chosen) {
          chosen->state = RUNNING;
          chosen->rr_ticks = 0;
          c->proc = chosen;
          swtch(&c->context, &chosen->context);
          mycpu()->intena = 0;
          c->proc = 0;
          release(&chosen->lock);
          found = 1;
        }
        continue;
      }

      // Q0 (RR): first RUNNABLE.  Q2 (FCFS): smallest queue_enter.
      int start = 0;
      if (q == 0) {
        acquire(&rr_lock);
        start = rr_last_index;
        release(&rr_lock);
      }

      for (int i = 0; i < NPROC; i++) {
        int idx = (start + i) % NPROC;
        p = &proc[idx];
        acquire(&p->lock);

        if (p->state != RUNNABLE || p->queue != q) {
          release(&p->lock);
          continue;
        }

        if (q == 0) {
          chosen = p;
          acquire(&rr_lock);
          rr_last_index = (idx + 1) % NPROC;
          release(&rr_lock);
          break;
        }

        if (chosen == 0) {
          chosen = p;
          continue;
        }

        if (p->queue_enter < chosen->queue_enter ||
            (p->queue_enter == chosen->queue_enter &&
             p->pid < chosen->pid)) {
          release(&chosen->lock);
          chosen = p;
          continue;
        }

        release(&p->lock);
      }

      if (chosen) {
        chosen->state = RUNNING;
        chosen->rr_ticks = 0;
        c->proc = chosen;
        swtch(&c->context, &chosen->context);
        mycpu()->intena = 0;
        c->proc = 0;
        release(&chosen->lock);
        found = 1;
      }
    }
    if (found == 0) {
      intr_on();
      asm volatile("wfi");
      intr_off();
    }

#else

    int found = 0;

    for(p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);

      if(p->state == RUNNABLE) {
        p->state = RUNNING;
        c->proc = p;

        swtch(&c->context, &p->context);
        mycpu()->intena = 0;
        // Process is done running for now.
        // It should have changed its state before coming back.
        c->proc = 0;
        found = 1;
      }

      release(&p->lock);
    }

    if(found == 0) {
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

  #ifdef SCHEDULER_MLFQ
  if (p->queue == 2)
    p->queue_enter = ticks;
  #endif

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
        #ifdef SCHEDULER_CFS
        cfs_place_entity(p);
        #endif
        #ifdef SCHEDULER_MLFQ
        p->queue_enter = ticks;
        p->wait_time = 0;
        #endif
        p->state = RUNNABLE;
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
        #ifdef SCHEDULER_CFS
        cfs_place_entity(p);
        #endif
        #ifdef SCHEDULER_MLFQ
        p->queue_enter = ticks;
        p->wait_time = 0;
        #endif
        p->state = RUNNABLE;
      }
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
  int weight;

  weight = nice_to_weight(nice);

  if(weight < 0)
    return -1;

  for(p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);

    if(p->state != UNUSED && p->pid == pid) {
      p->nice = nice;
      p->weight = weight;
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
    #ifdef SCHEDULER_CFS
    printk(" nice=%d vruntime=0x%lx", p->nice, p->vruntime);
    #endif
    #ifdef SCHEDULER_MLFQ
    printk(" q=%d wt=%d rr=%d", p->queue, p->wait_time, p->rr_ticks);
    #endif
    printk("\n");
  }
}
