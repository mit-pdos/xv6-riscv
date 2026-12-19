#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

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
  printf("rrtest FAIL: %s\n", msg);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  exit(1);
}

static void
test_quantum_validation(void)
{
  struct sched_stats st;

  if (getschedstats(&st) < 0)
    fail("getschedstats failed");
  if (st.cfg.policy != SCHED_RR || st.cfg.rr_quantum != RR_QUANTUM_DEFAULT)
    fail("unexpected initial RR config");

  if (setsched(SCHED_RR, -1) != -1)
    fail("negative quantum -1 not rejected");
  if (setsched(SCHED_RR, -50) != -1)
    fail("negative quantum -50 not rejected");
  if (setsched(SCHED_RR, RR_QUANTUM_MAX + 1) != -1)
    fail("quantum > max not rejected");

  if (getschedstats(&st) < 0 || st.cfg.rr_quantum != RR_QUANTUM_DEFAULT)
    fail("invalid quantum call mutated rr_quantum");

  if (setsched(SCHED_RR, 5) != 0)
    fail("setsched(SCHED_RR, 5) failed");
  if (getschedstats(&st) < 0 || st.cfg.rr_quantum != 5)
    fail("rr_quantum did not update to 5");

  // param == 0 must preserve current quantum (5).
  if (setsched(SCHED_RR, 0) != 0)
    fail("setsched(SCHED_RR, 0) failed");
  if (getschedstats(&st) < 0 || st.cfg.rr_quantum != 5)
    fail("setsched(SCHED_RR, 0) did not preserve quantum");

  if (setsched(SCHED_RR, RR_QUANTUM_MAX) != 0)
    fail("setsched(SCHED_RR, MAX) failed");
  if (setsched(SCHED_RR, RR_QUANTUM_MIN) != 0)
    fail("setsched(SCHED_RR, MIN) failed");

  printf("test_quantum_validation: PASS\n");
}

static uint
run_rr_batch(int quantum)
{
  if (setsched(SCHED_RR, quantum) < 0)
    fail("setsched failed in batch");

  uint total_sw = 0;
  uint rtimes[3];
  memset(rtimes, 0, sizeof(rtimes));

  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      fail("fork failed in RR batch");
    if (pid == 0) {
      cpu_burn(250000000ULL);
      exit(i);
    }
  }

  for (int i = 0; i < 3; i++) {
    int st = -1;
    struct proc_metrics m;
    if (waitx(&st, &m) < 0 || st < 0 || st > 2)
      fail("waitx failed in RR batch");
    rtimes[st] = m.rtime;
    total_sw += m.ctx_switches;
  }

  printf("  RR Q=%d: rtimes=[%d, %d, %d] total_switches=%d\n",
         quantum, rtimes[0], rtimes[1], rtimes[2], total_sw);
  return total_sw;
}

static void
test_quantum_scaling_and_rotation(void)
{
  uint sw1 = run_rr_batch(1);
  uint sw5 = run_rr_batch(5);
  uint sw15 = run_rr_batch(15);

  if (sw1 <= sw5)
    fail("expected fewer context switches at Q=5 than Q=1");
  if (sw5 <= sw15)
    fail("expected fewer context switches at Q=15 than Q=5");
  printf("test_quantum_scaling_and_rotation: PASS\n");
}

static void
test_runtime_quantum_change(void)
{
  if (setsched(SCHED_RR, 10) < 0)
    fail("setsched(RR, 10) failed");

  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      fail("fork failed in runtime change test");
    if (pid == 0) {
      cpu_burn(350000000ULL);
      exit(0);
    }
  }

  pause(3);
  if (setsched(SCHED_RR, 2) < 0)
    fail("live switch to Q=2 failed");
  pause(3);
  if (setsched(SCHED_RR, 6) < 0)
    fail("live switch to Q=6 failed");

  for (int i = 0; i < 3; i++) {
    int st = -1;
    struct proc_metrics m;
    if (waitx(&st, &m) < 0 || st != 0)
      fail("waitx failed after live quantum changes");
  }
  printf("test_runtime_quantum_change: PASS\n");
}

static void
test_sleep_before_quantum_expiry(void)
{
  if (setsched(SCHED_RR, 10) < 0)
    fail("setsched(RR, 10) failed");

  int hog = fork();
  if (hog < 0)
    fail("fork hog failed");
  if (hog == 0) {
    cpu_burn(250000000ULL);
    exit(1);
  }

  int sleeper = fork();
  if (sleeper < 0)
    fail("fork sleeper failed");
  if (sleeper == 0) {
    for (int i = 0; i < 3; i++)
      pause(2);
    exit(2);
  }

  struct proc_metrics m_hog, m_slp;
  memset(&m_hog, 0, sizeof(m_hog));
  memset(&m_slp, 0, sizeof(m_slp));
  for (int i = 0; i < 2; i++) {
    int st = 0;
    struct proc_metrics m;
    int pid = waitx(&st, &m);
    if (pid == hog)
      m_hog = m;
    else if (pid == sleeper)
      m_slp = m;
  }

  printf("  Q=10 hog: rtime=%d sw=%d | sleeper: rtime=%d stime=%d sw=%d\n",
         m_hog.rtime, m_hog.ctx_switches, m_slp.rtime, m_slp.stime,
         m_slp.ctx_switches);
  if (m_slp.stime < 4)
    fail("sleeper did not record expected sleep ticks");
  printf("test_sleep_before_quantum_expiry: PASS\n");
}

int
main(void)
{
  printf("=== SchedX Configurable Round Robin Test Suite ===\n");
  test_quantum_validation();
  test_quantum_scaling_and_rotation();
  test_runtime_quantum_change();
  test_sleep_before_quantum_expiry();

  if (setsched(SCHED_RR, RR_QUANTUM_DEFAULT) < 0)
    fail("failed to restore default RR quantum");
  printf("=== ALL RRTEST CHECKS PASSED ===\n");
  exit(0);
}
