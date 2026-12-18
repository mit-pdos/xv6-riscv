#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct spinlock tickslock;
uint ticks;
static int fpu_debug_count = 0;
extern char trampoline[], uservec[];

// in kernelvec.S, calls kerneltrap().
void kernelvec();

extern int devintr();

void
trapinit(void)
{
  initlock(&tickslock, "time");
}

// set up to take exceptions and traps while in the kernel.
void
trapinithart(void)
{
  w_stvec((uint64)kernelvec);
}

//
// handle an interrupt, exception, or system call from user space.
// called from, and returns to, trampoline.S
// return value is user satp for trampoline.S to switch to.
//
uint64
usertrap(void)
{
  int which_dev = 0;

  if ((r_sstatus() & SSTATUS_SPP) != 0)
    panic("usertrap: not from user mode");

  // send interrupts and exceptions to kerneltrap(),
  // since we're now in the kernel.
  w_stvec((uint64)kernelvec); //DOC: kernelvec

  struct proc *p = myproc();

  // Preserve the interrupted process's floating-point state before any
  // scheduling or syscall work. The kernel itself runs with FS=Off.
  w_sstatus((r_sstatus() & ~SSTATUS_FS_MASK) | SSTATUS_FS_DIRTY);
  fpu_save(&p->fpu);

  // Demo-only diagnostics: show the saved context for fputest.
  // F0/F10 are raw 64-bit register contents; FCSR is the FP status/control.
if (strncmp(p->name, "fputest", 7) == 0 &&
    (p->fpu.f[0] != 0 || p->fpu.f[10] != 0) &&
    fpu_debug_count < 32) {
    printk("[FPU SAVE] pid=%d name=%s F0=0x%lx F10=0x%lx FCSR=0x%x\n",
           p->pid, p->name, p->fpu.f[0], p->fpu.f[10], p->fpu.fcsr);
      fpu_debug_count++;
  }

  w_sstatus(r_sstatus() & ~SSTATUS_FS_MASK);

  // save user program counter.
  p->trapframe->epc = r_sepc();

  if (r_scause() == 8) {
    // system call

    if (killed(p))
      kexit(-1);

    // sepc points to the ecall instruction,
    // but we want to return to the next instruction.
    p->trapframe->epc += 4;

    // an interrupt will change sepc, scause, and sstatus,
    // so enable only now that we're done with those registers.
    intr_on();

    syscall();
  } else if ((which_dev = devintr()) != 0) {
    // ok
  } else if ((r_scause() == 15 || r_scause() == 13) &&
             vmfault(p->pagetable, p->sz, r_stval(),
                     (r_scause() == 13) ? 1 : 0) != 0) {
    // page fault on lazily-allocated page
  } else {
    printk("usertrap(): unexpected scause 0x%lx pid=%d\n", r_scause(), p->pid);
    printk("            sepc=0x%lx stval=0x%lx\n", r_sepc(), r_stval());
    setkilled(p);
  }

  if (killed(p))
    kexit(-1);

  // give up the CPU if this is a timer interrupt.
 // Account CPU usage and give up CPU on timer interrupt.
if (which_dev == 2) {
  mlfq_account_tick(p);
  yield();
}

  prepare_return();

  // the user page table to switch to, for trampoline.S
  uint64 satp = proc_satp(p);

  // return to trampoline.S; satp value in a0.
  return satp;
}

//
// set up trapframe and control registers for a return to user space
//
void
prepare_return(void)
{
  struct proc *p = myproc();

  // we're about to switch the destination of traps from
  // kerneltrap() to usertrap(). because a trap from kernel
  // code to usertrap would be a disaster, turn off interrupts.
  intr_off();

  // Restore this process's floating-point registers before returning to
  // user mode. Mark FS clean so user instructions can use the FPU normally.
  w_sstatus((r_sstatus() & ~SSTATUS_FS_MASK) | SSTATUS_FS_DIRTY);

  // Show the values about to be restored to the hardware FPU registers.
if (strncmp(p->name, "fputest", 7) == 0 &&
    (p->fpu.f[0] != 0 || p->fpu.f[10] != 0) &&
    fpu_debug_count < 32) {
    printk("[FPU RESTORE] pid=%d name=%s F0=0x%lx F10=0x%lx FCSR=0x%x\n",
           p->pid, p->name, p->fpu.f[0], p->fpu.f[10], p->fpu.fcsr);
    fpu_debug_count++;
}

  fpu_restore(&p->fpu);
  w_sstatus((r_sstatus() & ~SSTATUS_FS_MASK) | SSTATUS_FS_CLEAN);

  // send syscalls, interrupts, and exceptions to uservec in trampoline.S
  uint64 trampoline_uservec = TRAMPOLINE + (uservec - trampoline);
  w_stvec(trampoline_uservec);

  // set up trapframe values that uservec will need when
  // the process next traps into the kernel.
  p->trapframe->kernel_satp = r_satp();         // kernel page table
  p->trapframe->kernel_sp = p->kstack + PGSIZE; // process's kernel stack
  p->trapframe->kernel_trap = (uint64)usertrap;
  p->trapframe->kernel_hartid = r_tp(); // hartid for cpuid()

  // set up the registers that trampoline.S's sret will use
  // to get to user space.

  // set S Previous Privilege mode to User.
  unsigned long x = r_sstatus();
  x &= ~SSTATUS_SPP; // clear SPP to 0 for user mode
  x |= SSTATUS_SPIE; // enable interrupts in user mode
  w_sstatus(x);

  // set S Exception Program Counter to the saved user pc.
  w_sepc(p->trapframe->epc);
}

// interrupts and exceptions from kernel code go here via kernelvec,
// on whatever the current kernel stack is.
void
kerneltrap()
{
  int which_dev = 0;
  uint64 sepc = r_sepc();
  uint64 sstatus = r_sstatus();
  uint64 scause = r_scause();

  if ((sstatus & SSTATUS_SPP) == 0)
    panic("kerneltrap: not from supervisor mode");
  if (intr_get() != 0)
    panic("kerneltrap: interrupts enabled");

  if ((which_dev = devintr()) == 0) {
    // interrupt or trap from an unknown source
    printk("scause=0x%lx sepc=0x%lx stval=0x%lx\n", scause, r_sepc(),
           r_stval());
    panic("kerneltrap");
  }

  // Account CPU usage and yield on timer interrupt.
if (which_dev == 2 && myproc() != 0) {
  mlfq_account_tick(myproc());
  yield();
}

  // the yield() may have caused some traps to occur,
  // so restore trap registers for use by kernelvec.S's sepc instruction.
  w_sepc(sepc);
  w_sstatus(sstatus);
}

void
clockintr()
{
  int boost = 0;

  // Only CPU 0 updates the global tick counter.
  if (cpuid() == 0) {
    acquire(&tickslock);

    ticks++;

    // Check whether a priority boost is due.
    if (ticks % MLFQ_BOOST_INTERVAL == 0)
      boost = 1;

    wakeup(&ticks);

    release(&tickslock);

    // Run boost after releasing tickslock.
    if (boost)
      mlfq_boost();
  }

  // Schedule the next timer interrupt.
  w_stimecmp(r_time() + 1000000);
}



// check if it's an external interrupt or software interrupt,
// and handle it.
// returns 2 if timer interrupt,
// 1 if other device,
// 0 if not recognized.
int
devintr()
{
  uint64 scause = r_scause();

  if (scause == 0x8000000000000009L) {
    // this is a supervisor external interrupt, via PLIC.

    // irq indicates which device interrupted.
    int irq = plic_claim();

    if (irq == UART0_IRQ) {
      uartintr();
    } else if (irq == VIRTIO0_IRQ) {
      virtio_disk_intr();
    } else if (irq) {
      printk("unexpected interrupt irq=%d\n", irq);
    }

    // the PLIC allows each device to raise at most one
    // interrupt at a time; tell the PLIC the device is
    // now allowed to interrupt again.
    if (irq)
      plic_complete(irq);

    return 1;
  } else if (scause == 0x8000000000000005L) {
    // timer interrupt.
    clockintr();
    return 2;
  } else {
    return 0;
  }
}
