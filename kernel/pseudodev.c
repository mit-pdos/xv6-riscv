#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"

#define PSEUDO_NULL     0
#define PSEUDO_ZERO     1
#define PSEUDO_NULLSTAT 2

static struct {
  struct spinlock lock;
  uint64 written_bytes;
} nullstat;

int
pseudodev_read(int user_dst, uint64 dst, int n, int minor)
{
  switch(minor){
  case PSEUDO_NULL:
    return 0;  // EOF

  case PSEUDO_ZERO:
    for(int i = 0; i < n; i++){
      char c = 0;
      if(either_copyout(user_dst, dst + i, &c, 1) < 0)
        return -1;
    }
    return n;

  case PSEUDO_NULLSTAT:
    if(n != sizeof(uint64))
      return -1;
    acquire(&nullstat.lock);
    uint64 val = nullstat.written_bytes;
    release(&nullstat.lock);
    if(either_copyout(user_dst, dst, &val, sizeof(val)) < 0)
      return -1;
    return sizeof(val);

  default:
    return -1;
  }
}

int
pseudodev_write(int user_src, uint64 src, int n, int minor)
{
  switch(minor){
  case PSEUDO_NULL:
    return n;

  case PSEUDO_ZERO:
    return -1;

  case PSEUDO_NULLSTAT:
    acquire(&nullstat.lock);
    nullstat.written_bytes += n;
    release(&nullstat.lock);
    return n;

  default:
    return -1;
  }
}

void
pseudodev_init(void)
{
  initlock(&nullstat.lock, "nullstat");
  nullstat.written_bytes = 0;
  devsw[PSEUDODEV].read  = pseudodev_read;
  devsw[PSEUDODEV].write = pseudodev_write;
}
