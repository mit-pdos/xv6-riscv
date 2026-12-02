#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define NCHILD 5
#define TEST_DURATION 2400
#define MONITOR_INTERVAL 100

int bursts[NCHILD] = {2, 5, 10, 20, 30};

void
show_processes(void)
{
  struct pinfo info[64];

  int n = getprocs(info, 64);

  printf("\nPID    STATE    QUEUE    WAIT    BURST    CONFIDENCE\n");

  if (n < 0) {
    printf("getprocs failed\n");
    return;
  }

  for (int i = 0; i < n; i++) {
    printf("%d      %d        %d        %d       %d        %d\n",
           info[i].pid,
           info[i].state,
           info[i].queue,
           info[i].wait_time,
           info[i].burst_time,
           info[i].confidence);
  }
}

int
main(void)
{
  int start;

  printf("\n========== MLFQ FULL TEST ==========\n");

  printf("\nInitial process status:\n");
  show_processes();

  start = uptime();

  for (int i = 0; i < NCHILD; i++) {
    int pid = fork();

    if (pid < 0) {
      printf("Fork failed\n");
      exit(1);
    }

    if (pid == 0) {
      int child_start = uptime();
      volatile int work = 0;

      while (uptime() - child_start < TEST_DURATION) {
        for (int j = 0; j < 10000; j++)
          work++;
      }

      printf("Child PID %d finished. Burst=%d\n",
             getpid(), bursts[i]);

      exit(0);
    }

    if (setburst(pid, bursts[i], 100) < 0) {
      printf("setburst failed for PID %d\n", pid);
    }

    printf("Created child PID=%d Burst=%d\n",
           pid, bursts[i]);
  }

  printf("\nAll children created.\n");
  printf("Monitoring process states...\n");

  while (uptime() - start < TEST_DURATION) {
    printf("\n====================================\n");
    printf("Elapsed ticks: %d\n", uptime() - start);

    show_processes();

    // Busy wait instead of sleep.
    int wait_start = uptime();
    while (uptime() - wait_start < MONITOR_INTERVAL)
      ;
  }

  printf("\nWaiting for children to finish...\n");

  for (int i = 0; i < NCHILD; i++)
    wait(0);

  printf("\nFinal process status:\n");
  show_processes();

  printf("\n========== TEST FINISHED ==========\n");

  exit(0);
}
