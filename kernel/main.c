#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "mlfq.h"
#include "defs.h"

volatile static int started = 0;

// start() jumps here in supervisor mode on all CPUs.
void
main()
{
  if (cpuid() == 0) {
    consoleinit();
    printkinit();
    printk("\n");
    printk("xv6 kernel is booting\n");
#ifdef SCHED_MLFQ
    printk("planificador: MLFQ (quantum Q0=%d Q1=%d Q2=%d ticks, "
           "boost cada %d ticks)\n",
           Q0_TICKS, Q1_TICKS, Q2_TICKS, BOOST_TICKS);
#else
    printk("planificador: RR\n");
#endif
    printk("trazas: TRACE=%d\n", TRACE);
    printk("\n");
    kinit();            // physical page allocator
    kvminit();          // create kernel page table
    kvminithart();      // turn on paging
    procinit();         // process table
    trapinit();         // trap vectors
    trapinithart();     // install kernel trap vector
    plicinit();         // set up interrupt controller
    plicinithart();     // ask PLIC for device interrupts
    binit();            // buffer cache
    iinit();            // inode table
    fileinit();         // file table
    virtio_disk_init(); // emulated hard disk
    userinit();         // first user process

    __atomic_store_n(&started, 1, __ATOMIC_RELEASE);
  } else {
    while (__atomic_load_n(&started, __ATOMIC_ACQUIRE) == 0)
      ;

    printk("hart %d starting\n", cpuid());
    kvminithart();  // turn on paging
    trapinithart(); // install kernel trap vector
    plicinithart(); // ask PLIC for device interrupts
  }

  scheduler();
}
