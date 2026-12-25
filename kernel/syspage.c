#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

uint64
sys_ppage_info(void)
{
  ppage_info(myproc()->pagetable);
  return 0;
}
