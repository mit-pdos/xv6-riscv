#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"
#include "pinfo.h"

extern struct proc proc[NPROC];
extern struct spinlock wait_lock;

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
sys_getprocs(void)
{
  uint64 buf;
  int max;
  struct pinfo *ktmp;
  int count=0;
  struct proc *p;

  argaddr(0,&buf);
  argint(1,&max);

  if(max < 0)
    return -1;

  ktmp=(struct pinfo*)kalloc();
  if(ktmp==0)
    return -1;

  for(p=proc;p<&proc[NPROC] && count<max; p++){
    acquire(&wait_lock);
    acquire(&p->lock);

    if(p->state != UNUSED){
      ktmp[count].pid= p->pid;
      ktmp[count].state= p->state;
      ktmp[count].sz=p->sz;
      safestrcpy(ktmp[count].name, p->name, sizeof(p->name));

      if(p->parent){
        ktmp[count].ppid=p->parent->pid;
      }
      else
        ktmp[count].ppid=0;

      ktmp[count].queue = p->queue;
      ktmp[count].wait_time = p->wait_time;
      ktmp[count].confidence = p->confidence;
      ktmp[count].burst_time = p->burst_time;

      count++;
    }
    release(&p->lock);
    release(&wait_lock);
}
  if(count>0){
    int result=copyout(myproc()->pagetable,myproc()->sz,buf, (char*)ktmp, count*sizeof(struct pinfo));
    if(result<0){
      kfree((char*)ktmp);
      return -1;
    }
  }
  kfree((char*)ktmp);
  return count;
}

uint64
sys_setnice(void)
{
  int pid;
  int nice;

  argint(0, &pid);
  argint(1, &nice);

  return ksetnice(pid, nice);
}

uint64
sys_setburst(void)
{
  int pid;
  int burst;
  int conf;

  argint(0, &pid);
  argint(1, &burst);
  argint(2, &conf);

  return ksetburst(pid, burst, conf);
}
