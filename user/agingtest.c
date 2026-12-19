#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

static struct proc_info ptable[NPROC];

static void
cpu_burn(uint64 iters)
{
  volatile uint64 acc = 0;
  for (uint64 i = 0; i < iters; i++) {
    acc += (i ^ (acc >> 3));
  }
}

static void
fail(const char *msg)
{
  printf("agingtest FAIL: %s\n", msg);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  exit(1);
}

static int
find_proc_info(int pid, struct proc_info *out)
{
  int n = getprocinfo(ptable, NPROC);
  for (int i = 0; i < n; i++) {
    if (ptable[i].pid == pid) {
      *out = ptable[i];
      return 0;
    }
  }
  return -1;
}

static void
test_aging_params(void)
{
  if (setsched(SCHED_PRIORITY, -2) != -1)
    fail("invalid aging param -2 not rejected");
  if (setsched(SCHED_PRIORITY, AGING_INTERVAL_MAX + 1) != -1)
    fail("invalid aging param > max not rejected");
  if (setsched(SCHED_PRIORITY, 2) != 0)
    fail("valid aging param 2 rejected");
  printf("test_aging_params: PASS\n");
}

static void
test_sleeping_not_aged(void)
{
  if (setsched(SCHED_PRIORITY, 1) < 0)
    fail("setsched failed");
  setpriority(0, 0);

  int spid = fork();
  if (spid < 0)
    fail("fork sleeper failed");
  if (spid == 0) {
    pause(15);
    exit(0);
  }
  setpriority(spid, 25);

  // Let sleeper enter SLEEPING, then wait 6 ticks and verify eff_prio == 25.
  pause(6);
  int ep = getpriority(spid);
  printf("  sleeper pid=%d base=25 eff_after_sleep=%d\n", spid, ep);
  if (ep != 25)
    fail("sleeping process was incorrectly boosted by aging");

  wait(0);
  printf("test_sleeping_not_aged: PASS\n");
}

static void
test_bounds_clamping(void)
{
  if (setsched(SCHED_PRIORITY, 1) < 0)
    fail("setsched failed");
  setpriority(0, 0);

  int hog = fork();
  if (hog < 0)
    fail("fork hog failed");
  if (hog == 0) {
    cpu_burn(250000000ULL);
    exit(0);
  }
  setpriority(hog, 0);

  int waiter = fork();
  if (waiter < 0)
    fail("fork waiter failed");
  if (waiter == 0) {
    cpu_burn(50000000ULL);
    exit(0);
  }
  setpriority(waiter, 2);

  // Let waiter wait behind prio-0 hog; eff_prio must clamp at PRIO_MIN (0).
  pause(5);
  int ep = getpriority(waiter);
  printf("  clamp waiter pid=%d eff_prio=%d (min=%d)\n", waiter, ep, PRIO_MIN);
  if (ep < PRIO_MIN || ep > PRIO_MAX)
    fail("effective priority escaped valid bounds");

  wait(0);
  wait(0);
  printf("test_bounds_clamping: PASS\n");
}

static void
test_starvation_prevention(void)
{
  if (setsched(SCHED_PRIORITY, 1) < 0)
    fail("setsched failed");
  setpriority(0, 0);

  int hog = fork();
  if (hog < 0)
    fail("fork hog failed");
  if (hog == 0) {
    cpu_burn(600000000ULL);
    exit(1);
  }
  setpriority(hog, 4);

  int low = fork();
  if (low < 0)
    fail("fork low failed");
  if (low == 0) {
    cpu_burn(60000000ULL);
    exit(2);
  }
  setpriority(low, 14);

  // Sample mid-run to verify low receives aging boost while base_prio stays 14.
  pause(5);
  struct proc_info info;
  if (find_proc_info(low, &info) == 0) {
    printf("  mid-run low pid=%d base=%d eff=%d rtime=%d wtime=%d\n",
           low, info.base_prio, info.eff_prio, info.rtime, info.wtime);
    if (info.base_prio != 14)
      fail("aging corrupted base_prio");
    if (info.eff_prio >= 14 && info.rtime == 0)
      fail("waiting low-priority process received neither boost nor CPU");
  }

  // Wait for both and verify low-priority job got CPU and finished.
  int low_done = 0;
  struct proc_metrics m_hog, m_low;
  for (int i = 0; i < 2; i++) {
    int st = 0;
    struct proc_metrics m;
    int pid = waitx(&st, &m);
    if (pid == low) {
      m_low = m;
      low_done = 1;
    } else if (pid == hog) {
      m_hog = m;
    }
  }
  if (!low_done)
    fail("low-priority process did not finish");
  printf("  final hog: rtime=%d wtime=%d etime=%d\n",
         m_hog.rtime, m_hog.wtime, m_hog.etime);
  printf("  final low: rtime=%d wtime=%d etime=%d\n",
         m_low.rtime, m_low.wtime, m_low.etime);
  printf("test_starvation_prevention: PASS\n");
}

int
main(void)
{
  printf("=== SchedX Dynamic Priority Aging Test Suite ===\n");
  test_aging_params();
  test_sleeping_not_aged();
  test_bounds_clamping();
  test_starvation_prevention();

  setpriority(0, PRIO_DEFAULT);
  if (setsched(SCHED_RR, RR_QUANTUM_DEFAULT) < 0)
    fail("failed to restore SCHED_RR");

  printf("=== ALL AGINGTEST CHECKS PASSED ===\n");
  exit(0);
}
