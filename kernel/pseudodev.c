
#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"
#include "proc.h"

// младшие номера устройств
#define MINOR_NULL      0
#define MINOR_ZERO      1
#define MINOR_NULLSTAT  2

#define PSEUDO_DEBUG 1

static struct spinlock nullstat_lock;
static uint64 nullstat_bytes;

void
pseudoinit(void)
{
  initlock(&nullstat_lock, "nullstat");
  nullstat_bytes = 0;

  devsw[PSEUDO].read = pseudoread;
  devsw[PSEUDO].write = pseudowrite;
}

int
pseudoread(int user_dst, uint64 dst, int n, int minor)
{
#if PSEUDO_DEBUG
  printk("[pseudoread] pid=%d minor=%d n=%d\n",
         myproc() ? myproc()->pid : -1, minor, n);
#endif

  switch (minor) {

  case MINOR_NULL:
    return 0;

  case MINOR_ZERO: {
    char zeros[64];
    int off = 0;

    memset(zeros, 0, sizeof(zeros));

    while (off < n) {
      int nn = sizeof(zeros);
      if (nn > n - off)
        nn = n - off;

      if (either_copyout(user_dst, dst + off, zeros, nn) == -1) {
        if (off == 0)
          return -1;
        break;
      }
      off += nn;
    }
    return off;
  }

  case MINOR_NULLSTAT: {
    uint64 snapshot;

    if (n != (int)sizeof(uint64))
      return -1;

    acquire(&nullstat_lock);
    snapshot = nullstat_bytes;
    release(&nullstat_lock);

    if (either_copyout(user_dst, dst, (char *)&snapshot,
                       sizeof(snapshot)) == -1)
      return -1;

    return (int)sizeof(uint64);
  }

  default:
    return -1;
  }
}

int
pseudowrite(int user_src, uint64 src, int n, int minor)
{
#if PSEUDO_DEBUG
  printk("[pseudowrite] pid=%d minor=%d n=%d\n",
         myproc() ? myproc()->pid : -1, minor, n);
#endif

  if (n < 0)
    return -1;

  switch (minor) {

  case MINOR_NULL:
    // Данные даже не читаем из пользователя — просто сообщаем об успехе.
    return n;

  case MINOR_NULLSTAT:
    // Данные отбрасываем, но учитываем их количество.
    acquire(&nullstat_lock);
    nullstat_bytes += (uint64)n;
    release(&nullstat_lock);
    return n;

  case MINOR_ZERO:
  default:
    // zero писать нельзя; неизвестные minor — тоже ошибка.
    return -1;
  }
}