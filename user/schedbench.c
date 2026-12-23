// schedbench: measures how good the scheduler is, and gives it a score.
// Run with:  make BENCH=1 qemu   then type  schedbench
// Do NOT modify this file or workload.h.
#include "kernel/types.h"
#include "kernel/pstat.h"
#include "user/user.h"
#include "user/workload.h"

#define NJOBS ((int)(sizeof(jobs) / sizeof(jobs[0])))
#define UNIT 20 // chunks of work in one unit

struct result {
  int job, response, turnaround;
};

void
chunk(void)
{
  // written in assembly so that every compiler produces the same loop:
  // exactly 2 instructions x 312500 times.
  long n = 312500;
  asm volatile("1: addi %0, %0, -1\n"
               "   bnez %0, 1b"
               : "+r"(n));
}

int
now(void)
{
  struct pstat st;
  procstat(&st);
  return st.now;
}

void
runjob(int i, int start_tick, int start_ms, int out)
{
  struct job *j = &jobs[i];
  struct result r;

  int d = start_tick + j->arrive - uptime();
  if (d > 0)
    pause(d); // not arrived yet

  int arrival = start_ms + j->arrive * 100;
  r.job = i;
  r.response = now() - arrival;

  if (j->interactive) {
    for (int k = 0; k < j->cpu; k++) {
      pause(1);
      chunk();
      chunk();
    }
  } else {
    for (int k = 0; k < j->cpu * UNIT; k++)
      chunk();
  }

  r.turnaround = now() - arrival;
  if (r.response < 0)
    r.response = 0;
  write(out, &r, sizeof(r));
  exit(0);
}

// 100 = same as original xv6, 200 = twice as good. Limited to 300.
int
points(int base, int yours)
{
  int p = (base + 100) * 100 / (yours + 100);
  return p > 300 ? 300 : p;
}

int
main(void)
{
  int out[2], start[2], msg[2];
  static struct result r[sizeof(jobs) / sizeof(jobs[0])];
  struct result one;

  printf("schedbench: running %d jobs, please wait...\n", NJOBS);

  // how long does one unit of work take with nothing else running?
  pause(1);
  int t = now();
  for (int k = 0; k < 5 * UNIT; k++)
    chunk();
  int unit_ms = (now() - t) / 5;
  if (unit_ms < 1)
    unit_ms = 1;

  if (pipe(out) < 0 || pipe(start) < 0) {
    printf("schedbench: pipe failed\n");
    exit(1);
  }

  for (int i = 0; i < NJOBS; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("schedbench: fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      close(start[1]);
      if (read(start[0], msg, sizeof(msg)) != sizeof(msg))
        exit(1);
      runjob(i, msg[0], msg[1], out[1]);
    }
  }

  pause(5); // let every job reach the starting line
  msg[0] = uptime() + 3;
  msg[1] = now() + 300;
  for (int i = 0; i < NJOBS; i++)
    write(start[1], msg, sizeof(msg));
  close(out[1]);

  for (int i = 0; i < NJOBS; i++) {
    if (read(out[0], &one, sizeof(one)) != sizeof(one)) {
      printf("schedbench: a job failed\n");
      exit(1);
    }
    r[one.job] = one;
  }
  for (int i = 0; i < NJOBS; i++)
    wait(0);

  int turn = 0, resp = 0, inter = 0, ncpu = 0, ninter = 0, worst = 0;
  printf("\njob\ttype\tarrive\tsize\tresp\tturn (ms)\n");
  for (int i = 0; i < NJOBS; i++) {
    printf("%d\t%s\t%d\t%d\t%d\t%d\n", i + 1,
           jobs[i].interactive ? "inter" : "cpu", jobs[i].arrive, jobs[i].cpu,
           r[i].response, r[i].turnaround);
    resp += r[i].response;
    if (jobs[i].interactive) {
      inter += r[i].turnaround;
      ninter++;
    } else {
      turn += r[i].turnaround;
      ncpu++;
      // slowdown x100: how many times longer than running alone
      int slow = r[i].turnaround * 100 / (jobs[i].cpu * unit_ms);
      if (slow > worst)
        worst = slow;
    }
  }
  turn /= ncpu;
  inter /= ninter;
  resp /= NJOBS;

  int s1 = points(BASE_TURN, turn);
  int s2 = points(BASE_RESP, resp);
  int s3 = points(BASE_INTER, inter);
  int s4 = points(BASE_WORST, worst);

  printf("\n                          value\tpoints\tweight\n");
  printf("Avg turnaround (ms)       %d\t%d\t40%%\n", turn, s1);
  printf("Avg response (ms)         %d\t%d\t20%%\n", resp, s2);
  printf("Interactive finish (ms)   %d\t%d\t20%%\n", inter, s3);
  printf("Worst slowdown (x100)     %d\t%d\t20%%\n", worst, s4);
  printf("\nSCORE: %d   (original xv6 = 100)\n",
         (4 * s1 + 2 * s2 + 2 * s3 + 2 * s4) / 10);
  exit(0);
}
