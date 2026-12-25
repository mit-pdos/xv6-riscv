#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "proc.h"
#include "defs.h"
#include "pstree.h"

extern struct proc proc[NPROC];
extern struct spinlock wait_lock;

static int
proctree(uint64 addr, int max)
{
  struct proc *p;
  struct pstree_entry entries[NPROC];
  int n = 0;

  acquire(&wait_lock);
  for(p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->state != UNUSED && n < NPROC){
      entries[n].pid = p->pid;
      entries[n].state = p->state;
      safestrcpy(entries[n].name, p->name, sizeof(entries[n].name));
      entries[n].ppid = p->parent ? p->parent->pid : 0;
      n++;
    }
    release(&p->lock);
  }
  release(&wait_lock);

  if(n > max)
    n = max;

  if(n > 0 && copyout(myproc()->pagetable, myproc()->sz, addr, (char *)entries,
                       n * sizeof(struct pstree_entry)) < 0)
    return -1;

  return n;
}

uint64
sys_pstree(void)
{
  uint64 addr;
  int max;

  argaddr(0, &addr);
  argint(1, &max);
  if(max < 0)
    return -1;
  return proctree(addr, max);
}

