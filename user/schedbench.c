// schedbench: measures how well the scheduler performs.
// Run with:  make BENCH=1 qemu   then type  schedbench
#include "kernel/types.h"
#include "kernel/pstat.h"
#include "user/user.h"

#define NJOBS 5

// Same work on every run, so results can be compared.
// If the jobs finish too fast or too slow on your computer, change WORK
// once, before taking any measurement.
#define WORK 20

int length[NJOBS] = {30, 10, 20, 5, 15}; // size of each job
int prio[NJOBS] = {5, 2, 4, 1, 3};       // lower number = more important

struct result {
  int job, response, turnaround, waiting, switches;
};

void
chunk(void)
{
  for (volatile int i = 0; i < 100000; i++)
    ;
}

// print x / NJOBS with one decimal place
void
average(char *name, int x)
{
  int v = x * 10 / NJOBS;
  printf("%s %d.%d\n", name, v / 10, v % 10);
}

int
main(void)
{
  int go[2], out[2], start[2];
  struct result r[NJOBS], one;

  printf("schedbench: please wait...\n");
  setpriority(0); // the benchmark itself must not be delayed

  if (pipe(go) < 0 || pipe(out) < 0 || pipe(start) < 0) {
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
      char c;
      int t0;
      struct pstat before, after;

      close(go[1]);
      close(start[1]);
      setpriority(prio[i]);
      read(go[0], &c, 1); // wait until all jobs are ready

      int begin = uptime();
      procstat(&before);
      read(start[0], &t0, sizeof(t0));
      for (int j = 0; j < length[i] * WORK; j++)
        chunk();
      procstat(&after);
      int end = uptime();

      one.job = i;
      one.response = begin - t0;
      one.turnaround = end - t0;
      one.waiting = one.turnaround - (after.rtime - before.rtime);
      if (one.waiting < 0)
        one.waiting = 0;
      one.switches = after.nsched - before.nsched + 1;
      write(out[1], &one, sizeof(one));
      exit(0);
    }
  }

  pause(5); // give every job time to reach the starting line
  int t0 = uptime();
  for (int i = 0; i < NJOBS; i++)
    write(start[1], &t0, sizeof(t0));
  close(go[1]); // start!

  for (int i = 0; i < NJOBS; i++) {
    if (read(out[0], &one, sizeof(one)) != sizeof(one)) {
      printf("schedbench: a job failed\n");
      exit(1);
    }
    r[one.job] = one;
  }
  int total = uptime() - t0;
  for (int i = 0; i < NJOBS; i++)
    wait(0);

  int resp = 0, turn = 0, waiting = 0, sw = 0;
  printf("\njob\tprio\tlength\tresp\tturn\twait\tswitches\n");
  for (int i = 0; i < NJOBS; i++) {
    printf("%d\t%d\t%d\t%d\t%d\t%d\t%d\n", i + 1, prio[i], length[i],
           r[i].response, r[i].turnaround, r[i].waiting, r[i].switches);
    resp += r[i].response;
    turn += r[i].turnaround;
    waiting += r[i].waiting;
    sw += r[i].switches;
  }
  printf("\n");
  average("Average response time:  ", resp);
  average("Average turnaround time:", turn);
  average("Average waiting time:   ", waiting);
  printf("Total context switches:  %d\n", sw);
  printf("Total time:              %d\n", total);
  printf("(all times are in ticks, 1 tick = about 0.1 s)\n");
  exit(0);
}
