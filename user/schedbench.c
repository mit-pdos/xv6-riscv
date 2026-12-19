#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/schedx.h"
#include "user/user.h"

#define BENCH_JOBS 4
#define NUM_MODES  5

struct bench_mode {
  const char *label;
  int policy;
  int param;
};

static struct bench_mode modes[NUM_MODES] = {
  {"RR(Q=1) ", SCHED_RR, 1},
  {"RR(Q=4) ", SCHED_RR, 4},
  {"FCFS    ", SCHED_FCFS, 0},
  {"PRIO+Age", SCHED_PRIORITY, 4},
  {"MLFQ    ", SCHED_MLFQ, 40},
};

struct bench_summary {
  const char *label;
  int jobs;
  uint elapsed_ticks;
  uint avg_cpu_x10;
  uint avg_wait_x10;
  uint avg_turn_x10;
  uint avg_resp_x10;
  uint total_sw;
  uint cpu_util_x10;
};

static struct bench_summary results[NUM_MODES];

static void
cpu_burn(uint64 iters)
{
  volatile uint64 acc = 0;
  for (uint64 i = 0; i < iters; i++)
    acc += (i ^ (acc >> 3));
}

static void
print_fp10(uint val_x10, int width)
{
  char buf[20];
  uint whole = val_x10 / 10;
  uint frac = val_x10 % 10;
  char tmp[16];
  int t = 0, idx = 0;

  if (whole == 0) {
    tmp[t++] = '0';
  } else {
    while (whole > 0 && t < 15) {
      tmp[t++] = '0' + (whole % 10);
      whole /= 10;
    }
  }
  while (t > 0)
    buf[idx++] = tmp[--t];
  buf[idx++] = '.';
  buf[idx++] = '0' + frac;
  buf[idx] = '\0';

  printf("%s", buf);
  for (int i = idx; i < width; i++)
    printf(" ");
}

static void
print_int_pad(uint val, int width)
{
  char buf[16];
  char tmp[16];
  int t = 0, idx = 0;
  if (val == 0) {
    buf[idx++] = '0';
  } else {
    while (val > 0 && t < 15) {
      tmp[t++] = '0' + (val % 10);
      val /= 10;
    }
    while (t > 0)
      buf[idx++] = tmp[--t];
  }
  buf[idx] = '\0';
  printf("%s", buf);
  for (int i = idx; i < width; i++)
    printf(" ");
}

// workload_id: 0 = CPU-bound, 1 = IO-bound, 2 = Mixed (2 CPU hogs + 2 IO)
static void
run_worker(int workload_id, int idx)
{
  if (workload_id == 0) {
    // Heterogeneous CPU-bound: jobs 0,1 long (~8 ticks), jobs 2,3 short (~3 ticks)
    uint64 iters = (idx < 2) ? 220000000ULL : 80000000ULL;
    cpu_burn(iters);
  } else if (workload_id == 1) {
    // Interactive/IO-style: 3 rounds of pause(2) + short burst
    for (int r = 0; r < 3; r++) {
      pause(2);
      cpu_burn(8000000ULL);
    }
  } else {
    // Mixed: jobs 0,1 long CPU hogs; jobs 2,3 interactive sleepers
    if (idx < 2) {
      cpu_burn(240000000ULL);
    } else {
      for (int r = 0; r < 3; r++) {
        pause(2);
        cpu_burn(6000000ULL);
      }
    }
  }
  exit(idx);
}

static void
run_mode(int workload_id, int mode_idx, struct bench_summary *out)
{
  struct bench_mode *bm = &modes[mode_idx];
  struct sched_stats s0, s1;

  if (setsched(bm->policy, bm->param) < 0) {
    printf("schedbench FAIL: setsched(%s) failed\n", bm->label);
    setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
    exit(1);
  }

  // Keep parent at highest priority while spawning so all workers enter
  // ready state together before competing.
  setpriority(0, PRIO_MIN);
  getschedstats(&s0);

  int prios[BENCH_JOBS] = {20, 18, 6, 4}; // lower prio for hogs, higher for short/IO
  for (int i = 0; i < BENCH_JOBS; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("schedbench FAIL: fork failed\n");
      setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
      exit(1);
    }
    if (pid == 0) {
      run_worker(workload_id, i);
    }
    setpriority(pid, prios[i]);
  }

  // Drop parent priority while waiting so workers are not disturbed.
  setpriority(0, PRIO_MAX);

  uint sum_cpu = 0, sum_wait = 0, sum_turn = 0, sum_resp = 0, sum_sw = 0;
  for (int i = 0; i < BENCH_JOBS; i++) {
    int st = -1;
    struct proc_metrics m;
    if (waitx(&st, &m) < 0) {
      printf("schedbench FAIL: waitx failed\n");
      setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
      exit(1);
    }
    sum_cpu += m.rtime;
    sum_wait += m.wtime;
    if (m.etime >= m.ctime)
      sum_turn += (m.etime - m.ctime);
    if (m.first_run_tick >= 0 && (uint)m.first_run_tick >= m.ctime)
      sum_resp += ((uint)m.first_run_tick - m.ctime);
    sum_sw += m.ctx_switches;
  }

  getschedstats(&s1);
  setpriority(0, PRIO_DEFAULT);

  uint db = 0, di = 0;
  for (int c = 0; c < NCPU; c++) {
    if (s1.cpu_busy_ticks[c] >= s0.cpu_busy_ticks[c])
      db += (s1.cpu_busy_ticks[c] - s0.cpu_busy_ticks[c]);
    if (s1.cpu_idle_ticks[c] >= s0.cpu_idle_ticks[c])
      di += (s1.cpu_idle_ticks[c] - s0.cpu_idle_ticks[c]);
  }
  uint dtot = db + di;

  out->label = bm->label;
  out->jobs = BENCH_JOBS;
  out->elapsed_ticks = (s1.total_ticks >= s0.total_ticks)
                           ? (s1.total_ticks - s0.total_ticks)
                           : 0;
  out->avg_cpu_x10 = (sum_cpu * 10) / BENCH_JOBS;
  out->avg_wait_x10 = (sum_wait * 10) / BENCH_JOBS;
  out->avg_turn_x10 = (sum_turn * 10) / BENCH_JOBS;
  out->avg_resp_x10 = (sum_resp * 10) / BENCH_JOBS;
  out->total_sw = sum_sw;
  out->cpu_util_x10 = dtot ? (db * 1000) / dtot : 0;
}

static void
run_workload_table(int workload_id, const char *title)
{
  printf("\n--- Workload: %s (%d worker procs) ---\n", title, BENCH_JOBS);
  for (int m = 0; m < NUM_MODES; m++) {
    run_mode(workload_id, m, &results[m]);
  }

  printf("Policy    AvgCPU  AvgWait AvgTurn AvgResp WorkerSW Elapsed SysUtil%%\n");
  for (int m = 0; m < NUM_MODES; m++) {
    struct bench_summary *r = &results[m];
    printf("%s  ", r->label);
    print_fp10(r->avg_cpu_x10, 8);
    print_fp10(r->avg_wait_x10, 8);
    print_fp10(r->avg_turn_x10, 8);
    print_fp10(r->avg_resp_x10, 8);
    print_int_pad(r->total_sw, 9);
    print_int_pad(r->elapsed_ticks, 8);
    print_fp10(r->cpu_util_x10, 0);
    printf("%%\n");
  }
}

int
main(int argc, char *argv[])
{
  printf("=== SchedX Scheduling Benchmark & Comparison Tool ===\n");
  printf("Note: AvgCPU/Wait/Turn/Resp/WorkerSW measure worker children only (via waitx).\n");
  printf("      SysUtil%% is system-wide delta CPU utilization during each batch.\n");
  printf("      Unsupported metrics: sub-tick cycle latency, voluntary vs involuntary SW split.\n");

  if (argc >= 2 && strcmp(argv[1], "cpu") == 0) {
    run_workload_table(0, "CPU-Bound (2 long + 2 short)");
  } else if (argc >= 2 && strcmp(argv[1], "io") == 0) {
    run_workload_table(1, "IO/Sleep-Bound (4 interactive)");
  } else if (argc >= 2 && strcmp(argv[1], "mixed") == 0) {
    run_workload_table(2, "Mixed (2 CPU hogs + 2 interactive)");
  } else {
    run_workload_table(0, "CPU-Bound (2 long + 2 short)");
    run_workload_table(1, "IO/Sleep-Bound (4 interactive)");
    run_workload_table(2, "Mixed (2 CPU hogs + 2 interactive)");
  }

  setpriority(0, PRIO_DEFAULT);
  setsched(SCHED_RR, RR_QUANTUM_DEFAULT);
  printf("\n=== BENCHMARK COMPLETE ===\n");
  exit(0);
}
