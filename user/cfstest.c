#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define WORK 100000000

int
main(int argc, char *argv[])
{
  int pid;
  int status;
  int start, end;

  printf("Scheduler comparison test\n");

  pid = fork();

  if (pid < 0)
    exit(1);

  if (pid == 0) {
    setnice(getpid(), -10);

    start = uptime();

    volatile int x = 0;
    for (int i = 0; i < WORK; i++)
      x += i;

    end = uptime();

    printf("Child 1 (nice=-10): %d ticks\n", end - start);
    exit(0);
  }

  pid = fork();

  if (pid < 0) {
    wait(&status);
    exit(1);
  }

  if (pid == 0) {
    setnice(getpid(), 10);

    start = uptime();

    volatile int x = 0;
    for (int i = 0; i < WORK; i++)
      x += i;

    end = uptime();

    printf("Child 2 (nice=10): %d ticks\n", end - start);
    exit(0);
  }

  wait(&status);
  wait(&status);

  printf("Test completed\n");
  exit(0);
}
