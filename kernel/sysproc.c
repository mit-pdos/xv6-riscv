#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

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
    if (schedx_check_mem_limit(myproc(), addr + (uint64)n) < 0)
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
sys_setsched(void)
{
  int policy, param;

  argint(0, &policy);
  argint(1, &param);
  return schedx_set_policy(policy, param);
}

uint64
sys_getschedstats(void)
{
  uint64 addr;

  argaddr(0, &addr);
  return schedx_get_stats(addr);
}

uint64
sys_setpriority(void)
{
  int pid, prio;

  argint(0, &pid);
  argint(1, &prio);
  return schedx_set_priority(pid, prio);
}

uint64
sys_getpriority(void)
{
  int pid;

  argint(0, &pid);
  return schedx_get_priority(pid);
}

uint64
sys_waitx(void)
{
  uint64 status_addr, metrics_addr;

  argaddr(0, &status_addr);
  argaddr(1, &metrics_addr);
  return kwaitx(status_addr, metrics_addr);
}

uint64
sys_getprocinfo(void)
{
  uint64 addr;
  int max;

  argaddr(0, &addr);
  argint(1, &max);
  return schedx_get_procinfo(addr, max);
}

uint64
sys_setcpulimit(void)
{
  int pid;
  int max_ticks;

  argint(0, &pid);
  argint(1, &max_ticks);
  if (max_ticks < 0)
    return -1;
  return schedx_set_cpu_limit(pid, (uint)max_ticks);
}

uint64
sys_setmemlimit(void)
{
  int pid;
  uint64 max_bytes;

  argint(0, &pid);
  argaddr(1, &max_bytes);
  return schedx_set_mem_limit(pid, max_bytes);
}
