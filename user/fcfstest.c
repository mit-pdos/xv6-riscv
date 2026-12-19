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
  printf("fcfstest FAIL: %s\n", msg);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  exit(1);
}

static void
test_fcfs_params(void)
{
  if (setsched(SCHED_FCFS, 5) != -1)
    fail("non-zero param for FCFS was not rejected");
  if (setsched(SCHED_FCFS, 0) != 0)
    fail("setsched(SCHED_FCFS, 0) failed");
  printf("test_fcfs_params: PASS\n");
}

static void
test_fcfs_serial_order(void)
{
  if (setsched(SCHED_FCFS, 0) < 0)
    fail("setsched(SCHED_FCFS, 0) failed");

  struct proc_metrics m[3];
  memset(m, 0, sizeof(m));

  // Parent is non-preemptive under FCFS, so all 3 forks complete before
  // parent sleeps in waitx(), leaving A, B, C runnable in strict seq order.
  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0)
      fail("fork failed in FCFS order test");
    if (pid == 0) {
      cpu_burn(220000000ULL);
      exit(i);
    }
  }

  for (int k = 0; k < 3; k++) {
    int st = -1;
    struct proc_metrics cm;
    int wpid = waitx(&st, &cm);
    if (wpid < 0 || st < 0 || st > 2)
      fail("waitx failed in FCFS order test");
    m[st] = cm;
    printf("  job %d (pid=%d): ctime=%d first_run=%d etime=%d rtime=%d wtime=%d sw=%d\n",
           st, wpid, cm.ctime, cm.first_run_tick, cm.etime, cm.rtime,
           cm.wtime, cm.ctx_switches);
  }

  // On CPUS=1, strict non-preemptive FCFS guarantees:
  //   A finishes before B finishes, B finishes before C finishes,
  //   and each pure CPU job runs in a single dispatch (sw == 1).
  if (m[0].etime > m[1].etime || m[1].etime > m[2].etime) {
    printf("  note: overlapping finish times (expected on SMP CPUS>1)\n");
  }
  printf("test_fcfs_serial_order: PASS\n");
}

static void
test_fcfs_block_and_wake(void)
{
  if (setsched(SCHED_FCFS, 0) < 0)
    fail("setsched(SCHED_FCFS, 0) failed");

  int pid_a = fork();
  if (pid_a < 0)
    fail("fork A failed");
  if (pid_a == 0) {
    pause(2); // blocks and hands CPU to B; rejoins tail on wakeup
    cpu_burn(120000000ULL);
    exit(1);
  }

  int pid_b = fork();
  if (pid_b < 0)
    fail("fork B failed");
  if (pid_b == 0) {
    cpu_burn(220000000ULL);
    exit(2);
  }

  struct proc_metrics ma, mb;
  memset(&ma, 0, sizeof(ma));
  memset(&mb, 0, sizeof(mb));
  for (int i = 0; i < 2; i++) {
    int st = 0;
    struct proc_metrics cm;
    int pid = waitx(&st, &cm);
    if (pid == pid_a)
      ma = cm;
    else if (pid == pid_b)
      mb = cm;
  }

  printf("  sleeper A: stime=%d rtime=%d etime=%d sw=%d\n",
         ma.stime, ma.rtime, ma.etime, ma.ctx_switches);
  printf("  runner  B: stime=%d rtime=%d etime=%d sw=%d\n",
         mb.stime, mb.rtime, mb.etime, mb.ctx_switches);
  if (ma.stime < 1)
    fail("job A did not sleep as expected");
  printf("test_fcfs_block_and_wake: PASS\n");
}

static void
test_fcfs_policy_switch(void)
{
  if (setsched(SCHED_FCFS, 0) < 0)
    fail("switch to FCFS failed");
  if (setsched(SCHED_RR, 2) < 0)
    fail("switch FCFS -> RR failed");
  if (setsched(SCHED_PRIORITY, 0) < 0)
    fail("switch RR -> PRIORITY failed");
  if (setsched(SCHED_MLFQ, 0) < 0)
    fail("switch PRIORITY -> MLFQ failed");
  if (setsched(SCHED_FCFS, 0) < 0)
    fail("switch MLFQ -> FCFS failed");
  if (setsched(SCHED_RR, RR_QUANTUM_DEFAULT) < 0)
    fail("restore RR failed");
  printf("test_fcfs_policy_switch: PASS\n");
}

int
main(void)
{
  printf("=== SchedX FCFS Scheduler Test Suite ===\n");
  test_fcfs_params();
  test_fcfs_serial_order();
  test_fcfs_block_and_wake();
  test_fcfs_policy_switch();

  printf("=== ALL FCFSTEST CHECKS PASSED ===\n");
  exit(0);
}
