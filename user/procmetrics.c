#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/procstats.h"
#include "user/user.h"

#define NCHILD 3

static volatile uint64 value;

static void
cpu_work(int count)
{
  int i;

  for (i = 0; i < count; i++)
    value += (uint64)i * 17 + 3;
}

static void
print_stats(int pid, struct proc_stats *stats)
{
  printf("%d %ld %ld %ld %ld %ld %ld\n", pid, stats->turnaround_time,
         stats->response_time, stats->running_time, stats->waiting_time,
         stats->sleeping_time, stats->dispatches);
}

static void
collect(int start, int children)
{
  struct proc_stats stats;
  uint64 turnaround = 0;
  uint64 response = 0;
  int i;
  int pid;
  int elapsed;

  printf("PID TURN RESP CPU WAIT SLEEP DISP\n");
  for (i = 0; i < children; i++) {
    pid = waitstats(&stats);
    if (pid < 0) {
      printf("waitstats failed\n");
      exit(1);
    }
    print_stats(pid, &stats);
    turnaround += stats.turnaround_time;
    response += stats.response_time;
  }

  elapsed = uptime() - start;
  if (elapsed == 0)
    elapsed = 1;
  printf("average turnaround %ld\n", turnaround / children);
  printf("average response %ld\n", response / children);
  printf("throughput %d processes per 100 ticks\n", children  * 100 / elapsed);
}

static void
cpu_experiment(void)
{
  int i;
  int pid;
  int start = uptime();

  printf("CPU-bound experiment\n");
  for (i = 0; i < NCHILD; i++) {
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      cpu_work(10000000);
      exit(0);
    }
  }
  collect(start, NCHILD);
}

static void
mixed_experiment(void)
{
  int i;
  int pid;
  int start = uptime();

  printf("CPU and sleeping experiment\n");
  for (i = 0; i < NCHILD; i++) {
    pid = fork();
    if (pid < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      if (i == 2) {
        cpu_work(2000000);
        pause(2);
        cpu_work(2000000);
        pause(2);
        cpu_work(2000000);
      } else {
        cpu_work(6000000);
      }
      exit(0);
    }
  }
  collect(start, NCHILD);
}

int
main(void)
{
  printf("process metric units are RISC-V time counter increments\n");
  cpu_experiment();
  mixed_experiment();
  exit(0);
}
