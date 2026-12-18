
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define CHILDREN 4

int
main(void)
{
  int pid;
  int pids[CHILDREN];
  int status;
  int i;
  volatile int work;

  printf("\n========== ASID PROCESS TEST ==========\n");
  printf("Creating %d concurrent child processes...\n\n", CHILDREN);

  for (i = 0; i < CHILDREN; i++) {
    pid = fork();

    if (pid < 0) {
      printf("FAIL: fork failed\n");
      exit(1);
    }

    if (pid == 0) {
      printf("[CHILD] PID=%d started\n", getpid());

      // Keep the process alive briefly for concurrent scheduling.
      for (work = 0; work < 3000000; work++)
        ;

      printf("[CHILD] PID=%d finished\n", getpid());
      exit(0);
    }

    pids[i] = pid;
    printf("[PARENT] Created child PID=%d\n", pid);
  }

  printf("\nWaiting for child processes...\n");

  for (i = 0; i < CHILDREN; i++) {
    if (wait(&status) < 0 || status != 0) {
      printf("FAIL: child process error\n");
      exit(1);
    }
  }

  printf("\nChild process PID list:\n");

  for (i = 0; i < CHILDREN; i++)
    printf("Child %d: PID=%d\n", i + 1, pids[i]);

  printf("\nPASS: All four child processes completed.\n");
  printf("Check kernel [ASID TEST] messages for actual ASIDs.\n");
  printf("=======================================\n");

  exit(0);
}
