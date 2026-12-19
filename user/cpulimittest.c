#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

static void
fail(const char *msg)
{
  printf("cpulimittest FAIL: %s\n", msg);
  setcpulimit(0, 0);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  exit(1);
}

static void
cpu_burn(uint64 iters)
{
  volatile uint64 acc = 0;
  for (uint64 i = 0; i < iters; i++)
    acc += (i ^ (acc >> 3));
}

static void
test_validation(void)
{
  if (setcpulimit(1, 5) != -1)
    fail("setting cpu limit on initproc was not rejected");
  if (setcpulimit(99999, 5) != -1)
    fail("setting cpu limit on nonexistent pid was not rejected");
  if (setcpulimit(0, (uint)-5) != -1)
    fail("negative cpu limit was not rejected");
  if (setcpulimit(0, 0) != 0)
    fail("clearing cpu limit (0) failed");
  printf("test_validation: PASS\n");
}

static void
test_limit_kills_runaway(int policy, const char *pname, uint limit)
{
  if (setsched(policy, 0) < 0)
    fail("setsched failed");

  int pid = fork();
  if (pid < 0)
    fail("fork runaway failed");
  if (pid == 0) {
    if (setcpulimit(0, limit) < 0)
      exit(99);
    for (;;)
      cpu_burn(10000000ULL);
  }

  int st = 0;
  struct proc_metrics m;
  if (waitx(&st, &m) != pid)
    fail("waitx failed on runaway child");

  printf("  [%s] limit=%d -> exit=%d rtime=%d limit_killed=%d\n",
         pname, limit, st, m.rtime, m.limit_killed);
  if (st != -1 || m.limit_killed != LIMIT_CPU)
    fail("runaway process was not terminated by CPU limit");
  if (m.rtime < limit || m.rtime > limit + 1)
    fail("CPU limit enforcement tick count out of expected range");
}

static void
test_sleeper_not_penalized(void)
{
  if (setsched(SCHED_RR, RR_QUANTUM_DEFAULT) < 0)
    fail("setsched RR failed");

  int pid = fork();
  if (pid < 0)
    fail("fork sleeper failed");
  if (pid == 0) {
    if (setcpulimit(0, 5) < 0)
      exit(99);
    for (int i = 0; i < 6; i++)
      pause(2);
    exit(0);
  }

  int st = -1;
  struct proc_metrics m;
  if (waitx(&st, &m) != pid)
    fail("waitx failed on sleeper");
  printf("  sleeper (limit=5): exit=%d rtime=%d stime=%d limit_killed=%d\n",
         st, m.rtime, m.stime, m.limit_killed);
  if (st != 0 || m.limit_killed != LIMIT_NONE || m.stime < 10)
    fail("sleeping process was wrongly penalized by CPU limit");
  printf("test_sleeper_not_penalized: PASS\n");
}

static void
test_unlimited_and_clear(void)
{
  int pid = fork();
  if (pid < 0)
    fail("fork unlimited failed");
  if (pid == 0) {
    // Set tight limit then clear it back to 0 (unlimited).
    if (setcpulimit(0, 2) < 0 || setcpulimit(0, 0) < 0)
      exit(99);
    cpu_burn(220000000ULL);
    exit(0);
  }

  int st = -1;
  struct proc_metrics m;
  if (waitx(&st, &m) != pid)
    fail("waitx failed on unlimited child");
  printf("  unlimited (cleared): exit=%d rtime=%d limit_killed=%d\n",
         st, m.rtime, m.limit_killed);
  if (st != 0 || m.limit_killed != LIMIT_NONE || m.rtime < 4)
    fail("unlimited process did not complete normally");
  printf("test_unlimited_and_clear: PASS\n");
}

static void
test_fork_inheritance(void)
{
  if (setcpulimit(0, 5) < 0)
    fail("parent setcpulimit(5) failed");

  int pid = fork();
  if (pid < 0)
    fail("fork inherit failed");
  if (pid == 0) {
    // Inherits cpu_limit=5 with fresh rtime=0.
    for (;;)
      cpu_burn(10000000ULL);
  }

  // Clear parent's own limit before waiting.
  if (setcpulimit(0, 0) < 0)
    fail("parent clear limit failed");

  int st = 0;
  struct proc_metrics m;
  if (waitx(&st, &m) != pid)
    fail("waitx failed on inherited child");
  printf("  inherited (limit=5): exit=%d rtime=%d limit_killed=%d\n",
         st, m.rtime, m.limit_killed);
  if (st != -1 || m.limit_killed != LIMIT_CPU || m.rtime < 5 || m.rtime > 6)
    fail("forked child did not enforce inherited CPU limit");
  printf("test_fork_inheritance: PASS\n");
}

int
main(void)
{
  printf("=== SchedX CPU Time Limit Manager Test Suite ===\n");
  test_validation();
  test_limit_kills_runaway(SCHED_RR, "RR", 8);
  test_limit_kills_runaway(SCHED_FCFS, "FCFS", 6);
  printf("test_runaway_enforcement: PASS\n");
  test_sleeper_not_penalized();
  test_unlimited_and_clear();
  test_fork_inheritance();

  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  printf("=== ALL CPULIMITTEST CHECKS PASSED ===\n");
  exit(0);
}
