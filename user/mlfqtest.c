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
  printf("mlfqtest FAIL: %s\n", msg);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  exit(1);
}

static int
find_proc(int pid, struct proc_info *out)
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
test_mlfq_params(void)
{
  if (setsched(SCHED_MLFQ, MLFQ_BOOST_MIN - 1) != -1)
    fail("boost_ticks < min not rejected");
  if (setsched(SCHED_MLFQ, MLFQ_BOOST_MAX + 1) != -1)
    fail("boost_ticks > max not rejected");
  if (setsched(SCHED_MLFQ, 25) != 0)
    fail("valid setsched(SCHED_MLFQ, 25) failed");
  printf("test_mlfq_params: PASS\n");
}

static void
test_demotion_and_boost(void)
{
  // Use boost interval of 18 ticks so hog demotes 0->1->2->3 (7 ticks) and
  // then gets boosted back to 0 within 18 ticks.
  if (setsched(SCHED_MLFQ, 18) < 0)
    fail("setsched(SCHED_MLFQ, 18) failed");

  int hog = fork();
  if (hog < 0)
    fail("fork hog failed");
  if (hog == 0) {
    cpu_burn(900000000ULL);
    exit(0);
  }

  int max_level_seen = 0;
  int boosted_after_q3 = 0;
  struct proc_info info;

  for (int t = 0; t < 28; t++) {
    pause(1);
    if (find_proc(hog, &info) == 0) {
      if (info.mlfq_level > max_level_seen)
        max_level_seen = info.mlfq_level;
      if (max_level_seen == MLFQ_LEVELS - 1 && info.mlfq_level == 0)
        boosted_after_q3 = 1;
    }
  }

  int st = -1;
  struct proc_metrics m;
  waitx(&st, &m);
  printf("  hog max_level=%d boosted_after_q3=%d rtime=%d wtime=%d sw=%d\n",
         max_level_seen, boosted_after_q3, m.rtime, m.wtime, m.ctx_switches);
  if (max_level_seen < MLFQ_LEVELS - 1)
    fail("CPU-intensive process did not demote to Q3");
  if (!boosted_after_q3)
    fail("periodic priority boost did not promote Q3 process back to Q0");
  printf("test_demotion_and_boost: PASS\n");
}

static void
test_interactive_vs_hog(void)
{
  if (setsched(SCHED_MLFQ, 50) < 0)
    fail("setsched(SCHED_MLFQ, 50) failed");

  int hog = fork();
  if (hog < 0)
    fail("fork hog failed");
  if (hog == 0) {
    cpu_burn(600000000ULL);
    exit(1);
  }

  // Let hog demote toward lower queues, then spawn interactive sleeper.
  pause(4);

  int io = fork();
  if (io < 0)
    fail("fork io failed");
  if (io == 0) {
    for (int i = 0; i < 4; i++) {
      pause(2);
      cpu_burn(2000000ULL);
    }
    exit(2);
  }

  struct proc_metrics m_hog, m_io;
  memset(&m_hog, 0, sizeof(m_hog));
  memset(&m_io, 0, sizeof(m_io));
  for (int i = 0; i < 2; i++) {
    int st = 0;
    struct proc_metrics m;
    int pid = waitx(&st, &m);
    if (pid == hog)
      m_hog = m;
    else if (pid == io)
      m_io = m;
  }

  printf("  hog: rtime=%d wtime=%d etime=%d\n", m_hog.rtime, m_hog.wtime, m_hog.etime);
  printf("  io : rtime=%d wtime=%d stime=%d etime=%d\n",
         m_io.rtime, m_io.wtime, m_io.stime, m_io.etime);
  if (m_io.wtime > 5)
    fail("interactive job suffered excessive waiting time under MLFQ");
  printf("test_interactive_vs_hog: PASS\n");
}

static void
test_policy_switching_preserves_accounting(void)
{
  if (setsched(SCHED_MLFQ, 50) < 0)
    fail("setsched MLFQ failed");

  int worker = fork();
  if (worker < 0)
    fail("fork worker failed");
  if (worker == 0) {
    cpu_burn(400000000ULL);
    exit(0);
  }

  pause(3);
  struct proc_info before, after;
  if (find_proc(worker, &before) != 0)
    fail("worker disappeared too early");

  // Switch MLFQ -> PRIORITY -> RR -> MLFQ while worker is active.
  if (setsched(SCHED_PRIORITY, 0) < 0)
    fail("switch MLFQ -> PRIORITY failed");
  pause(2);
  if (setsched(SCHED_RR, 1) < 0)
    fail("switch PRIORITY -> RR failed");
  pause(2);
  if (setsched(SCHED_MLFQ, 50) < 0)
    fail("switch RR -> MLFQ failed");

  if (find_proc(worker, &after) == 0) {
    printf("  worker before rtime=%d -> after rtime=%d (wtime %d -> %d)\n",
           before.rtime, after.rtime, before.wtime, after.wtime);
    if (after.rtime < before.rtime || after.wtime < before.wtime)
      fail("policy switch reset historical accounting!");
  }

  int st = -1;
  struct proc_metrics m;
  waitx(&st, &m);
  if (m.rtime < before.rtime)
    fail("final worker rtime regressed across policy switches");
  printf("test_policy_switching_preserves_accounting: PASS\n");
}

int
main(void)
{
  printf("=== SchedX MLFQ Scheduler Test Suite ===\n");
  test_mlfq_params();
  test_demotion_and_boost();
  test_interactive_vs_hog();
  test_policy_switching_preserves_accounting();

  if (setsched(SCHED_RR, RR_QUANTUM_DEFAULT) < 0)
    fail("failed to restore SCHED_RR");
  printf("=== ALL MLFQTEST CHECKS PASSED ===\n");
  exit(0);
}
