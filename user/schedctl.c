#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

static const char *
policy_name(int policy, int quantum)
{
  switch (policy) {
  case SCHED_RR:
    return (quantum == RR_QUANTUM_DEFAULT) ? "RR (xv6 baseline)" : "RR (configurable)";
  case SCHED_FCFS:
    return "FCFS";
  case SCHED_PRIORITY:
    return "PRIORITY";
  case SCHED_MLFQ:
    return "MLFQ";
  default:
    return "UNKNOWN";
  }
}

static void
print_status(void)
{
  struct sched_stats st;
  if (getschedstats(&st) < 0) {
    printf("schedctl: getschedstats failed\n");
    exit(1);
  }

  printf("SchedX Status:\n");
  printf("  Active Policy  : %s (id=%d)\n",
         policy_name(st.cfg.policy, st.cfg.rr_quantum), st.cfg.policy);
  printf("  RR Quantum     : %d ticks\n", st.cfg.rr_quantum);
  printf("  Priority Aging : %s (interval=%d ticks)\n",
         st.cfg.aging_enabled ? "enabled" : "disabled", st.cfg.aging_interval);
  printf("  MLFQ Boost     : %d ticks (quanta: %d,%d,%d,%d)\n",
         st.cfg.mlfq_boost_ticks, st.cfg.mlfq_quanta[0], st.cfg.mlfq_quanta[1],
         st.cfg.mlfq_quanta[2], st.cfg.mlfq_quanta[3]);
  printf("  Uptime Ticks   : %d\n", st.total_ticks);
  printf("  Ctx Switches   : %d\n", st.total_ctx_switches);

  uint total_busy = 0, total_idle = 0;
  for (int i = 0; i < st.ncpus; i++) {
    uint b = st.cpu_busy_ticks[i];
    uint id = st.cpu_idle_ticks[i];
    if (b == 0 && id == 0)
      continue;
    total_busy += b;
    total_idle += id;
    uint tot = b + id;
    uint util_x10 = tot ? (b * 1000) / tot : 0;
    printf("  CPU %d          : busy=%d idle=%d util=%d.%d%%\n",
           i, b, id, util_x10 / 10, util_x10 % 10);
  }
  uint all = total_busy + total_idle;
  uint all_x10 = all ? (total_busy * 1000) / all : 0;
  printf("  Total CPU Util : %d.%d%%\n", all_x10 / 10, all_x10 % 10);
}

static void
cpu_burn(uint64 iters)
{
  volatile uint64 acc = 0;
  for (uint64 i = 0; i < iters; i++)
    acc += (i ^ (acc >> 3));
}

static void
run_selftest(void)
{
  struct sched_stats before, after;
  printf("=== SchedX Runtime Policy Selection Test ===\n");

  // 1. Reject invalid policy IDs.
  if (setsched(-1, 0) != -1 || setsched(4, 0) != -1 || setsched(99, 0) != -1) {
    printf("schedctl FAIL: invalid policy ID not rejected\n");
    exit(1);
  }
  printf("invalid_policy_rejection: PASS\n");

  if (getschedstats(&before) < 0) {
    printf("schedctl FAIL: getschedstats failed\n");
    exit(1);
  }

  // 2. Spawn concurrent CPU + IO workers and switch rapidly across all policies.
  int pids[3];
  for (int i = 0; i < 3; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("schedctl FAIL: fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      if (i == 2) {
        for (int k = 0; k < 4; k++)
          pause(2);
      } else {
        cpu_burn(300000000ULL);
      }
      exit(0);
    }
    pids[i] = pid;
  }
  (void)pids;

  int seq_policies[6] = {
    SCHED_PRIORITY, SCHED_MLFQ, SCHED_RR, SCHED_FCFS, SCHED_PRIORITY, SCHED_RR
  };
  int seq_params[6] = { 5, 30, 4, 0, 10, RR_QUANTUM_DEFAULT };

  for (int r = 0; r < 6; r++) {
    if (setsched(seq_policies[r], seq_params[r]) != 0) {
      printf("schedctl FAIL: switch %d (policy=%d) failed\n", r, seq_policies[r]);
      setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
      exit(1);
    }
    if (getschedstats(&after) < 0 || after.cfg.policy != seq_policies[r]) {
      printf("schedctl FAIL: policy mismatch after switch %d\n", r);
      setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
      exit(1);
    }
    if (after.total_ctx_switches < before.total_ctx_switches) {
      printf("schedctl FAIL: historical stats regressed\n");
      setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
      exit(1);
    }
    pause(2);
  }

  for (int i = 0; i < 3; i++) {
    int st = -1;
    struct proc_metrics m;
    if (waitx(&st, &m) < 0 || st != 0) {
      printf("schedctl FAIL: worker did not exit cleanly\n");
      setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
      exit(1);
    }
  }

  printf("live_multi_policy_switching: PASS\n");
  print_status();
  printf("=== ALL SCHEDCTL CHECKS PASSED ===\n");
}

static void
usage(void)
{
  printf("Usage:\n");
  printf("  schedctl [status]\n");
  printf("  schedctl baseline\n");
  printf("  schedctl rr [quantum]\n");
  printf("  schedctl fcfs\n");
  printf("  schedctl prio [aging_interval|off]\n");
  printf("  schedctl mlfq [boost_ticks]\n");
  printf("  schedctl test\n");
  exit(1);
}

int
main(int argc, char *argv[])
{
  if (argc < 2 || strcmp(argv[1], "status") == 0) {
    print_status();
    exit(0);
  }

  if (strcmp(argv[1], "test") == 0) {
    run_selftest();
    exit(0);
  }

  int policy = -1;
  int param = 0;

  if (strcmp(argv[1], "baseline") == 0) {
    policy = SCHED_RR;
    param = RR_QUANTUM_DEFAULT;
  } else if (strcmp(argv[1], "rr") == 0) {
    policy = SCHED_RR;
    if (argc >= 3)
      param = atoi(argv[2]);
  } else if (strcmp(argv[1], "fcfs") == 0) {
    policy = SCHED_FCFS;
    param = 0;
  } else if (strcmp(argv[1], "prio") == 0) {
    policy = SCHED_PRIORITY;
    if (argc >= 3) {
      if (strcmp(argv[2], "off") == 0)
        param = -1;
      else
        param = atoi(argv[2]);
    }
  } else if (strcmp(argv[1], "mlfq") == 0) {
    policy = SCHED_MLFQ;
    if (argc >= 3)
      param = atoi(argv[2]);
  } else {
    usage();
  }

  if (setsched(policy, param) < 0) {
    printf("schedctl: failed to set policy=%d param=%d\n", policy, param);
    exit(1);
  }
  print_status();
  exit(0);
}
