#include "types.h"
#include "riscv.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "defs.h"

static uint64 total_written = 0;
static struct spinlock pseudo_lock;

int 
pseudoread(short minor, int user_dst, uint64 dst, int n)
{
    if (n < 0) {
        return -1;
    }

    if (minor == DEV_NULL) {
        return 0;
    }
    
    if (minor == DEV_ZERO) {
        char zero = 0;

        for (int i = 0; i < n; i++) {
            if (either_copyout(user_dst, dst + i, &zero, 1) < 0) {
                return i > 0 ? i : -1;
            }
        }

        return n;
    }

    if (minor == DEV_NULLSTAT) {
        if (n != (int)sizeof(uint64)) {
            return -1;
        }
        acquire(&pseudo_lock);
        uint64 value = total_written;
        release(&pseudo_lock);
        if (either_copyout(user_dst, dst, (char *)&value, sizeof(value)) < 0) {
            return -1;
        }
        return sizeof(value);
    }

    return -1;
}


int 
pseudowrite(short minor, int user_src, uint64 src, int n)
{
    if (n < 0) {
        return -1;
    }

    if (minor == DEV_NULL) {
        return n;
    }
    
    if (minor == DEV_ZERO) {
        return -1;
    }

    if (minor == DEV_NULLSTAT) {
        acquire(&pseudo_lock);
        total_written += n;
        release(&pseudo_lock);
        return n;
    }
    
    return -1;
}

void
pseudoinit(void)
{
    initlock(&pseudo_lock, "pseudo");

    devsw[PSEUDO].read = pseudoread;
    devsw[PSEUDO].write = pseudowrite;
}