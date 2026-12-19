#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

// Static BSS buffer to stay safely within xv6's 4 KB user stack (USERSTACK=1).
static struct proc_info ptable[NPROC];

static const char *
state_name(int s)
{
  switch (s) {
  case 0:
    return "UNUSED";
  case 1:
    return "USED";
  case 2:
    return "SLEEP";
  case 3:
    return "RUNBLE";
  case 4:
    return "RUN";
  case 5:
    return "ZOMBIE";
  default:
    return "???";
  }
}

static const char *
policy_name(int policy, int quantum)
{
  switch (policy) {
  case SCHED_RR:
    return (quantum == RR_QUANTUM_DEFAULT) ? "RR(baseline)" : "RR";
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
print_padded_str(const char *s, int width)
{
  int len = strlen(s);
  printf("%s", s);
  for (int i = len; i < width; i++)
    printf(" ");
}

static void
print_padded_int(int val, int width)
{
  char buf[16];
  int neg = 0;
  int idx = 0;
  uint v;

  if (val < 0) {
    neg = 1;
    v = (uint)(-val);
  } else {
    v = (uint)val;
  }

  if (v == 0) {
    buf[idx++] = '0';
  } else {
    char tmp[16];
    int t = 0;
    while (v > 0 && t < 15) {
      tmp[t++] = '0' + (v % 10);
      v /= 10;
    }
    if (neg)
      buf[idx++] = '-';
    while (t > 0)
      buf[idx++] = tmp[--t];
  }
  buf[idx] = '\0';
  print_padded_str(buf, width);
}

static void
print_process_table(void)
{
  struct sched_stats st;
  if (getschedstats(&st) < 0) {
    printf("ps: getschedstats failed\n");
    exit(1);
  }

  uint total_busy = 0, total_idle = 0;
  for (int i = 0; i < NCPU; i++) {
    total_busy += st.cpu_busy_ticks[i];
    total_idle += st.cpu_idle_ticks[i];
  }
  uint all = total_busy + total_idle;
  uint util_x10 = all ? (total_busy * 1000) / all : 0;

  printf("Policy: %s | Ticks: %d | CPUs: %d | CPU Util: %d.%d%% | Switches: %d\n",
         policy_name(st.cfg.policy, st.cfg.rr_quantum), st.total_ticks,
         st.ncpus, util_x10 / 10, util_x10 % 10, st.total_ctx_switches);

  int n = getprocinfo(ptable, NPROC);
  if (n < 0) {
    printf("ps: getprocinfo failed\n");
    exit(1);
  }
  if (n == 0) {
    printf("(no active processes)\n");
    return;
  }

  printf("PID  PPID STATE   NAME          PRIO  Q   CPU  WAIT SLP  RESP TURN RUNS SZ(KB)\n");
  for (int i = 0; i < n; i++) {
    struct proc_info *p = &ptable[i];
    print_padded_int(p->pid, 5);
    print_padded_int(p->ppid, 5);
    print_padded_str(state_name(p->state), 8);
    print_padded_str(p->name, 14);
    print_padded_int(p->eff_prio, 6);
    print_padded_int(p->mlfq_level, 4);
    print_padded_int((int)p->rtime, 5);
    print_padded_int((int)p->wtime, 5);
    print_padded_int((int)p->stime, 5);

    if (p->first_run_tick >= 0 && (uint)p->first_run_tick >= p->ctime)
      print_padded_int((int)((uint)p->first_run_tick - p->ctime), 5);
    else
      print_padded_str("-", 5);

    if (p->state == 5 && p->etime >= p->ctime) { // ZOMBIE
      print_padded_int((int)(p->etime - p->ctime), 5);
    } else if (st.total_ticks >= p->ctime) {
      print_padded_int((int)(st.total_ticks - p->ctime), 5);
    } else {
      print_padded_str("-", 5);
    }

    print_padded_int((int)p->ctx_switches, 5);
    printf("%d\n", (int)(p->sz / 1024));
  }
}

static void
cpu_burn(uint64 iters)
{
  volatile uint64 acc = 0;
  for (uint64 i = 0; i < iters; i++)
    acc += (i ^ (acc >> 3));
}

static void
run_controlled_test(void)
{
  printf("=== Process Performance Analyzer Controlled Test ===\n");

  // 1. Controlled CPU-bound workload.
  int cpid = fork();
  if (cpid < 0) {
    printf("ps FAIL: fork cpu worker failed\n");
    exit(1);
  }
  if (cpid == 0) {
    cpu_burn(250000000ULL);
    exit(0);
  }

  // 2. Controlled sleep-bound workload (pause 10 ticks).
  int spid = fork();
  if (spid < 0) {
    printf("ps FAIL: fork sleep worker failed\n");
    exit(1);
  }
  if (spid == 0) {
    pause(10);
    exit(0);
  }

  pause(2);
  print_process_table();

  struct proc_metrics mc, ms;
  memset(&mc, 0, sizeof(mc));
  memset(&ms, 0, sizeof(ms));
  for (int i = 0; i < 2; i++) {
    int st = -1;
    struct proc_metrics m;
    int pid = waitx(&st, &m);
    if (pid == cpid)
      mc = m;
    else if (pid == spid)
      ms = m;
  }

  int c_turn = (int)(mc.etime - mc.ctime);
  int c_resp = (mc.first_run_tick >= 0) ? (int)((uint)mc.first_run_tick - mc.ctime) : -1;
  int s_turn = (int)(ms.etime - ms.ctime);
  int s_resp = (ms.first_run_tick >= 0) ? (int)((uint)ms.first_run_tick - ms.ctime) : -1;

  printf("CPU child  : cpu=%d wait=%d slp=%d resp=%d turn=%d runs=%d\n",
         mc.rtime, mc.wtime, mc.stime, c_resp, c_turn, mc.ctx_switches);
  printf("Sleep child: cpu=%d wait=%d slp=%d resp=%d turn=%d runs=%d\n",
         ms.rtime, ms.wtime, ms.stime, s_resp, s_turn, ms.ctx_switches);

  if (mc.rtime == 0 || mc.ctx_switches == 0 || c_resp < 0 || c_turn < (int)mc.rtime) {
    printf("ps FAIL: invalid CPU child metrics\n");
    exit(1);
  }
  if (ms.stime < 8 || s_turn < 10 || s_resp < 0) {
    printf("ps FAIL: invalid sleep child metrics\n");
    exit(1);
  }

  int c_sum = (int)(mc.rtime + mc.wtime + mc.stime);
  int diff = c_turn - c_sum;
  if (diff < -2 || diff > 2) {
    printf("ps FAIL: CPU child accounting mismatch (turn=%d vs sum=%d)\n", c_turn, c_sum);
    exit(1);
  }

  printf("=== ALL PS ANALYZER CHECKS PASSED ===\n");
}

int
main(int argc, char *argv[])
{
  if (argc >= 2 && strcmp(argv[1], "test") == 0) {
    run_controlled_test();
    exit(0);
  }
  print_process_table();
  exit(0);
}
