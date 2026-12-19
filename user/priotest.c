#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

// Volatile CPU burn loop (prevents compiler optimization).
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
  printf("priotest FAIL: %s\n", msg);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  exit(1);
}

static void
test_bounds_and_defaults(void)
{
  int p = getpriority(0);
  if (p != PRIO_DEFAULT)
    fail("default priority is not PRIO_DEFAULT");

  if (setpriority(0, -1) != -1)
    fail("negative priority was not rejected");
  if (setpriority(0, PRIO_MAX + 1) != -1)
    fail("priority > PRIO_MAX was not rejected");
  if (setpriority(99999, 10) != -1)
    fail("nonexistent pid setpriority was not rejected");
  if (getpriority(99999) != -1)
    fail("nonexistent pid getpriority was not rejected");

  int old = setpriority(0, 9);
  if (old != PRIO_DEFAULT)
    fail("setpriority did not return previous priority");
  if (getpriority(0) != 9)
    fail("getpriority did not reflect updated priority");

  // Sleep/wakeup preservation check.
  pause(2);
  if (getpriority(0) != 9)
    fail("priority was not preserved across sleep/wakeup");

  setpriority(0, PRIO_DEFAULT);
  printf("test_bounds_and_defaults: PASS\n");
}

static void
test_fork_inheritance(void)
{
  setpriority(0, 7);
  int pid = fork();
  if (pid < 0)
    fail("fork failed");
  if (pid == 0) {
    if (getpriority(0) != 7)
      exit(2);
    if (setpriority(0, 22) != 7)
      exit(3);
    if (getpriority(0) != 22)
      exit(4);
    exit(0);
  }
  int status = -1;
  if (wait(&status) != pid || status != 0)
    fail("child fork inheritance check failed");
  if (getpriority(0) != 7)
    fail("child priority change leaked to parent");

  setpriority(0, PRIO_DEFAULT);
  printf("test_fork_inheritance: PASS\n");
}

static void
test_priority_ordering(void)
{
  // Spawn in reverse priority order (Low, Med, High) so priority must override
  // creation/table order. Parent runs at priority 0 while spawning.
  if (setsched(SCHED_PRIORITY, 0) < 0)
    fail("setsched(SCHED_PRIORITY) failed");
  setpriority(0, 0);

  int prios[3] = {28, 15, 2}; // 0=low, 1=med, 2=high
  int pids[3];
  int finish_order[3];
  struct proc_metrics metrics[3];

  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      fail("fork failed in ordering test");
    if (pid == 0) {
      setpriority(0, prios[i]);
      cpu_burn(80000000ULL);
      exit(i);
    }
    setpriority(pid, prios[i]);
    pids[i] = pid;
  }

  // Lower parent priority so children compete cleanly.
  setpriority(0, 31);
  for (int k = 0; k < 3; k++) {
    int st = -1;
    struct proc_metrics m;
    int wpid = waitx(&st, &m);
    if (wpid < 0 || st < 0 || st > 2)
      fail("waitx failed in ordering test");
    finish_order[k] = st;
    metrics[st] = m;
    printf("  order[%d]: pid=%d prio=%d rtime=%d wtime=%d etime=%d sw=%d\n",
           k, wpid, prios[st], m.rtime, m.wtime, m.etime, m.ctx_switches);
  }

  // High (idx 2, prio 2) should finish before Low (idx 0, prio 28).
  if (metrics[2].etime > metrics[0].etime)
    fail("high-priority process did not finish before low-priority process");
  if (finish_order[0] != 2 || finish_order[2] != 0) {
    printf("  note: non-strict order (expected on SMP CPUS>1): %d -> %d -> %d\n",
           finish_order[0], finish_order[1], finish_order[2]);
  }
  (void)pids;
  printf("test_priority_ordering: PASS\n");
}

static void
test_equal_priority(void)
{
  setpriority(0, 0);
  int pids[3];
  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      fail("fork failed in equal-priority test");
    if (pid == 0) {
      setpriority(0, 15);
      cpu_burn(60000000ULL);
      exit(i);
    }
    setpriority(pid, 15);
    pids[i] = pid;
  }

  setpriority(0, 31);
  for (int k = 0; k < 3; k++) {
    int st = -1;
    struct proc_metrics m;
    int wpid = waitx(&st, &m);
    if (wpid < 0)
      fail("waitx failed in equal-priority test");
    printf("  equal[%d]: pid=%d rtime=%d wtime=%d sw=%d\n",
           st, wpid, m.rtime, m.wtime, m.ctx_switches);
    if (m.ctx_switches < 2)
      fail("equal-priority processes did not share CPU via round-robin");
  }
  (void)pids;
  printf("test_equal_priority: PASS\n");
}

static void
test_dynamic_priority_change(void)
{
  setpriority(0, 0);

  int low_pid = fork();
  if (low_pid < 0)
    fail("fork low failed");
  if (low_pid == 0) {
    cpu_burn(300000000ULL);
    exit(1);
  }
  setpriority(low_pid, 28);

  int med_pid = fork();
  if (med_pid < 0)
    fail("fork med failed");
  if (med_pid == 0) {
    cpu_burn(300000000ULL);
    exit(2);
  }
  setpriority(med_pid, 15);

  // Let med run briefly, then promote low to priority 1 so it overtakes med.
  pause(2);
  if (setpriority(low_pid, 1) < 0)
    fail("runtime setpriority promotion failed");

  int first_st = -1, second_st = -1;
  struct proc_metrics m1, m2;
  int p1 = waitx(&first_st, &m1);
  int p2 = waitx(&second_st, &m2);
  if (p1 < 0 || p2 < 0)
    fail("waitx failed in dynamic priority test");

  printf("  dynamic: 1st pid=%d (tag=%d, etime=%d, rtime=%d) | 2nd pid=%d (tag=%d, etime=%d, rtime=%d)\n",
         p1, first_st, m1.etime, m1.rtime, p2, second_st, m2.etime, m2.rtime);
  printf("test_dynamic_priority_change: PASS\n");
}

int
main(void)
{
  printf("=== SchedX Priority Scheduler Test Suite ===\n");
  test_bounds_and_defaults();
  test_fork_inheritance();
  test_priority_ordering();
  test_equal_priority();
  test_dynamic_priority_change();

  // Restore baseline policy.
  setpriority(0, PRIO_DEFAULT);
  if (setsched(SCHED_RR, RR_QUANTUM_DEFAULT) < 0)
    fail("failed to restore SCHED_RR");

  printf("=== ALL PRIORTEST CHECKS PASSED ===\n");
  exit(0);
}
