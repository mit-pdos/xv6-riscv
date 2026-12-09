// mlfqtest: demonstrates the three queues of the MLFQ scheduler.
// Designed for:  make qemu SCHEDULER=MLFQ CPUS=1  with AGING_LIMIT = 50.
//
// Timeline (in ticks, measured from the start of the test):
//   0        : all processes are created in queue 3 (shell is in queue 1)
//   0..70    : child 0 ("blocker") runs; queue 3 (FCFS) is never preempted,
//              so children 1 and 2 wait. After AGING_LIMIT ticks of waiting
//              they are promoted to queue 2.
//   80..180  : children 1 and 2 share the CPU under the SJF rule and count
//              how much work they get done. The child with the smaller
//              Time Burst and higher Confidence must get much more work done.
#include "kernel/types.h"
#include "kernel/pinfo.h"
#include "user/user.h"

#define BLOCK_TICKS   70
#define START_TICKS   80
#define WINDOW_TICKS  100

static char *states[] = {
  "UNUSED", "USED", "SLEEPING", "RUNNABLE", "RUNNING", "ZOMBIE"
};

static void
show(char *title)
{
  // static: the user stack is only one page, a 64-entry array does not fit
  static struct pinfo info[64];
  int n = getprocs(info, 64);

  printf("%s\n", title);
  for(int i = 0; i < n; i++){
    char *s = "?";
    if(info[i].state >= 0 && info[i].state < 6)
      s = states[info[i].state];
    printf("  pid=%d ppid=%d %s q=%d wait=%d burst=%d conf=%d %s\n",
           info[i].pid, info[i].ppid, s, info[i].qlevel, info[i].waittime,
           info[i].burst, info[i].confidence, info[i].name);
  }
}

int
main(void)
{
  int start = uptime();
  int tstart = start + START_TICKS;
  int tend = tstart + WINDOW_TICKS;
  int burst[3] = {2, 2, 10};     // child 0 keeps the defaults (2, 50)
  int conf[3]  = {50, 90, 50};
  int pids[3];

  for(int i = 0; i < 3; i++){
    int pid = fork();
    if(pid < 0){
      printf("fork failed\n");
      exit(1);
    }
    if(pid == 0){
      if(i == 0){
        // blocker: keeps the CPU in queue 3 for BLOCK_TICKS ticks
        while(uptime() < start + BLOCK_TICKS)
          ;
        printf("blocker (pid %d) done\n", getpid());
        exit(0);
      }
      // children 1 and 2: count work inside the common window [tstart, tend]
      int chunks = 0;
      for(;;){
        for(volatile int k = 0; k < 20000; k++)
          ;
        int t = uptime();
        if(t >= tend)
          break;
        if(t >= tstart)
          chunks++;
      }
      printf("child %d (pid %d, burst=%d, conf=%d): work=%d\n",
             i, getpid(), burst[i], conf[i], chunks);
      exit(0);
    }
    pids[i] = pid;
  }

  for(int i = 1; i < 3; i++)
    setsjf(pids[i], burst[i], conf[i]);

  show("--- right after fork: new processes in queue 3, shell in queue 1 ---");

  for(int i = 0; i < 3; i++)
    wait(0);

  show("--- end of test ---");
  exit(0);
}
