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

static struct spinlock rtc_lock;

static inline uint32
rtc_read_reg(uint64 addr)
{
  return *(volatile uint32 *)addr;
}

uint64
rtc_get_time(void)
{
  uint32 low, high;

  acquire(&rtc_lock);

  low  = rtc_read_reg(RTC_TIME_LOW);
  high = rtc_read_reg(RTC_TIME_HIGH);

  release(&rtc_lock);

  return ((uint64)high << 32) | low;
}

int
rtc_read(int user_dst, uint64 dst, int n, int minor)
{
  if(minor != 0)
    return -1;
  if(n != sizeof(uint64))
    return -1;

  uint64 t = rtc_get_time();
  if(either_copyout(user_dst, dst, &t, sizeof(t)) < 0)
    return -1;

  return sizeof(t);
}

int
rtc_write(int user_src, uint64 src, int n, int minor)
{
  return -1;
}

void
rtc_init(void)
{
  initlock(&rtc_lock, "rtc");
  devsw[RTC].read  = rtc_read;
  devsw[RTC].write = rtc_write;
}
