#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"
#include "pinfo.h"
#include "sysinfo.h"
#include "procinfo.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  
  return myproc()->pid;
}

uint64
sys_setnice(void)
{
    int value;
    struct proc *p = myproc();

    argint(0, &value);

    if(value < -2 || value > 2)
        return -1;

    acquire(&p->lock);
    p->nice_value = value;
    release(&p->lock);

    return 0;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_getpinfo(void)
{
    uint64 addr;
    struct proc *p = myproc();
    struct pinfo info;

    argaddr(0, &addr);

    acquire(&p->lock);

    info.pid = p->pid;
    info.queue_level = p->queue_level;
    info.nice_value = p->nice_value;
    info.total_cpu_ticks = p->total_cpu_ticks;
    info.slice_ticks = p->slice_ticks;

    release(&p->lock);

    if(copyout(p->pagetable, p->sz, addr,
               (char *)&info, sizeof(info)) < 0)
        return -1;

    return 0;
}


// Enable system-call tracing for the current process using a bitmask.
uint64
sys_trace(void)
{
  int mask;
  struct proc *p = myproc();

  argint(0, &mask);
  acquire(&p->lock);
  p->trace_mask = mask;
  release(&p->lock);
  return 0;
}

// Return free memory and the number of allocated processes.
uint64
sys_sysinfo(void)
{
  uint64 addr;
  struct proc *p = myproc();
  struct sysinfo_data info;

  argaddr(0, &addr);
  info.freemem = kfreemem();
  info.nproc = kproc_count();

  if (copyout(p->pagetable, p->sz, addr, (char *)&info, sizeof(info)) < 0)
    return -1;
  return 0;
}

// Return a snapshot of up to max process records to the caller.
uint64
sys_getprocs(void)
{
  uint64 addr;
  int max;
  int count;
  struct proc *p = myproc();
  struct procinfo info[MAX_PROC_INFO];

  argaddr(0, &addr);
  argint(1, &max);
  if (max < 0 || max > MAX_PROC_INFO)
    return -1;

  count = proc_snapshot(info, max);
  if (count < 0)
    return -1;
  if (count > 0 && copyout(p->pagetable, p->sz, addr, (char *)info,
                            count * sizeof(info[0])) < 0)
    return -1;
  return count;
}
