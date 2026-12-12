
#include "types.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "memlayout.h"
#include "riscv.h"
#include "defs.h"

static struct spinlock rtc_lock;

static uint64
rtctime(void)
{
    acquire(&rtc_lock);
    uint32 low = *(volatile uint32 *)RTC_TIME_LOW;
    __sync_synchronize();
    uint32 high = *(volatile uint32 *)RTC_TIME_HIGH;
    release(&rtc_lock);
    return ((uint64)high << 32) | low;
}

static int
rtcread(short minor, int user_dst, uint64 dst, int n)
{
    if (minor != 0)
        return -1;

    if (n != (int)sizeof(uint64))
        return -1;

    uint64 time = rtctime();

    if (either_copyout(user_dst, dst,
                       (char *)&time, sizeof(time)) < 0) {
        return -1;
    }

    return sizeof(time);
}


static int
rtcwrite(short minor, int user_src, uint64 src, int n)
{
    return -1;
}

void
rtcinit(void)
{
    initlock(&rtc_lock, "rtc");

    devsw[RTCDEV].read = rtcread;
    devsw[RTCDEV].write = rtcwrite;
}
