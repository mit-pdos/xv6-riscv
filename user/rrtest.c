#include "kernel/types.h"
#include "user/user.h"

#define WORKERS 3
#define RUN_TICKS 50

int
main(void)
{
  int gate[2], ready[2], children[WORKERS];
  int spawned = 0, failed = 0;
  char byte;

  if (pipe(gate) < 0 || pipe(ready) < 0)
    exit(1);

  for (; spawned < WORKERS; spawned++) {
    int pid = fork();
    if (pid < 0)
      break;
    if (pid == 0) {
      close(gate[1]);
      close(ready[0]);
      if (write(ready[1], "r", 1) != 1)
        exit(1);
      close(ready[1]);
      if (read(gate[0], &byte, 1) != 0)
        exit(1);
      close(gate[0]);

      uint start = uptime();
      while ((uint)uptime() - start < RUN_TICKS)
        ; // Stay runnable throughout the measurement.
      exit(0);
    }
    children[spawned] = pid;
  }

  close(gate[0]);
  close(ready[1]);
  for (int i = 0; i < spawned; i++)
    if (read(ready[0], &byte, 1) != 1)
      failed = 1;
  close(ready[0]);
  if (spawned == WORKERS && !failed)
    printf("rrtest workers: %d %d %d\n", children[0], children[1], children[2]);
  else
    failed = 1;
  close(gate[1]); // EOF releases all three workers together.

  for (int i = 0; i < spawned; i++) {
    int status;
    if (wait(&status) < 0 || status != 0)
      failed = 1;
  }
  printf("rrtest workers: %s\n", failed ? "FAIL" : "finished");
  exit(failed);
}
