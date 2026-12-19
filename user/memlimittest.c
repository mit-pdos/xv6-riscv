#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

static void
fail(const char *msg)
{
  printf("memlimittest FAIL: %s\n", msg);
  setmemlimit(0, 0);
  exit(1);
}

static void
test_validation(void)
{
  uint64 cur = (uint64)sbrk(0);

  if (setmemlimit(1, cur + 65536) != -1)
    fail("initproc setmemlimit was not rejected");
  if (setmemlimit(99999, cur + 65536) != -1)
    fail("nonexistent pid setmemlimit was not rejected");
  if (setmemlimit(0, 4096) != -1)
    fail("limit smaller than current sz was not rejected");
  if (setmemlimit(0, (uint64)-1) != -1)
    fail("limit above TRAPFRAME was not rejected");
  if (setmemlimit(0, 0) != 0)
    fail("clearing memlimit (0) failed");

  printf("test_validation: PASS (initial sz=%d bytes)\n", (int)cur);
}

static void
test_eager_and_shrink(void)
{
  uint64 cur = (uint64)sbrk(0);
  if (setmemlimit(0, cur + 16384) != 0)
    fail("setmemlimit(cur + 16KB) failed");

  // 1. Allocate 8 KB (within limit) and touch it.
  char *p1 = sbrk(8192);
  if (p1 == SBRK_ERROR)
    fail("sbrk(8192) below limit failed");
  p1[0] = 42;
  p1[8191] = 99;

  // 2. Attempt 12 KB more (would exceed 16 KB headroom -> must fail).
  if (sbrk(12288) != SBRK_ERROR)
    fail("sbrk(12288) beyond limit was not rejected");

  // 3. Shrink 8 KB and re-allocate 12 KB (now within 16 KB headroom).
  if (sbrk(-8192) == SBRK_ERROR)
    fail("sbrk(-8192) shrink failed");
  char *p2 = sbrk(12288);
  if (p2 == SBRK_ERROR)
    fail("sbrk(12288) after shrink failed");
  p2[0] = 7;
  p2[12287] = 11;

  // 4. Shrink back and clear limit.
  if (sbrk(-12288) == SBRK_ERROR)
    fail("sbrk(-12288) cleanup failed");
  if (setmemlimit(0, 0) != 0)
    fail("clear memlimit failed");

  printf("test_eager_and_shrink: PASS\n");
}

static void
test_lazy_sbrk(void)
{
  uint64 cur = (uint64)sbrk(0);
  if (setmemlimit(0, cur + 16384) != 0)
    fail("setmemlimit for lazy test failed");

  // Lazy growth beyond limit must fail immediately.
  if (sbrklazy(32768) != SBRK_ERROR)
    fail("sbrklazy(32768) bypassed memory limit");

  // Lazy growth within limit must succeed and fault in cleanly.
  char *p = sbrklazy(8192);
  if (p == SBRK_ERROR)
    fail("sbrklazy(8192) below limit failed");
  p[4096] = 55;
  if (p[4096] != 55)
    fail("lazy page fault readback mismatch");

  if (sbrk(-8192) == SBRK_ERROR)
    fail("shrink after lazy alloc failed");
  setmemlimit(0, 0);

  printf("test_lazy_sbrk: PASS\n");
}

static void
test_malloc_and_exec_enforcement(void)
{
  // Test malloc() failure under tight limit in an isolated child.
  int pid = fork();
  if (pid < 0)
    fail("fork for malloc test failed");
  if (pid == 0) {
    uint64 cur = (uint64)sbrk(0);
    if (setmemlimit(0, cur + 16384) != 0)
      exit(2);
    // umalloc morecore() asks sbrk() for >= 64 KB -> must return 0.
    void *m = malloc(4096);
    if (m != 0)
      exit(3);
    // Test exec() of a large binary (usertests) fails cleanly under tight cap.
    char *av[] = {"usertests", 0};
    if (exec("usertests", av) != -1)
      exit(4);
    exit(0);
  }
  int st = -1;
  if (wait(&st) != pid || st != 0)
    fail("malloc/exec limit enforcement child failed");

  printf("test_malloc_and_exec_enforcement: PASS\n");
}

static void
test_fork_inheritance_and_isolation(void)
{
  // Limited branch (child + grandchild).
  int lim_pid = fork();
  if (lim_pid < 0)
    fail("fork limited child failed");
  if (lim_pid == 0) {
    uint64 cur = (uint64)sbrk(0);
    if (setmemlimit(0, cur + 16384) != 0)
      exit(2);

    int gc = fork();
    if (gc < 0)
      exit(3);
    if (gc == 0) {
      // Grandchild inherits limit cur + 16384.
      if (sbrk(32768) != SBRK_ERROR)
        exit(4);
      if (sbrk(8192) == SBRK_ERROR)
        exit(5);
      exit(0);
    }
    int gst = -1;
    if (wait(&gst) != gc || gst != 0)
      exit(6);
    exit(0);
  }

  // Unlimited sibling allocates 128 KB unaffected by limited child.
  int unlim_pid = fork();
  if (unlim_pid < 0)
    fail("fork unlimited sibling failed");
  if (unlim_pid == 0) {
    char *big = sbrk(131072);
    if (big == SBRK_ERROR)
      exit(7);
    big[0] = 1;
    big[131071] = 2;
    exit(0);
  }

  for (int i = 0; i < 2; i++) {
    int st = -1;
    if (wait(&st) < 0 || st != 0)
      fail("fork inheritance/isolation child failed");
  }

  printf("test_fork_inheritance_and_isolation: PASS\n");
}

int
main(void)
{
  printf("=== SchedX Process Memory Limit Manager Test Suite ===\n");
  test_validation();
  test_eager_and_shrink();
  test_lazy_sbrk();
  test_malloc_and_exec_enforcement();
  test_fork_inheritance_and_isolation();

  printf("=== ALL MEMLIMITTEST CHECKS PASSED ===\n");
  exit(0);
}
