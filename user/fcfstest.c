#include "kernel/types.h"
#include "user/user.h"

// Run on one CPU. Each worker writes a start and finish marker around
// several uninterrupted timer ticks. Four bytes fit in an empty pipe.
static void
worker(int fd, char marker)
{
  if (write(fd, &marker, 1) != 1)
    exit(1);
  uint start = uptime();
  while ((uint)uptime() - start < 4)
    ;
  exit(write(fd, &marker, 1) == 1 ? 0 : 1);
}

int
main(void)
{
  int gate[2], ready[2], events[2];
  char byte, order[5] = {0};

  if (pipe(gate) < 0 || pipe(ready) < 0 || pipe(events) < 0)
    exit(1);

  int older = fork();
  if (older < 0)
    exit(1);
  if (older == 0) {
    close(gate[1]);
    if (write(ready[1], "r", 1) != 1 || read(gate[0], &byte, 1) != 1)
      exit(1);
    worker(events[1], 'A');
  }

  close(ready[1]);
  if (read(ready[0], &byte, 1) != 1)
    exit(1);
  int younger = fork();
  if (younger == 0)
    worker(events[1], 'B');
  if (younger < 0)
    exit(1);

  // B entered queue 3 at fork. A re-enters when this write wakes it.
  if (write(gate[1], "g", 1) != 1)
    exit(1);
  close(events[1]);
  for (int i = 0; i < 4 && read(events[0], &order[i], 1) == 1; i++)
    ;
  int ok = strcmp(order, "BBAA") == 0;
  for (int i = 0; i < 2; i++) {
    int status;
    if (wait(&status) < 0 || status != 0)
      ok = 0;
  }
  printf("fcfstest: %s (expected BBAA, observed %s)\n", ok ? "PASS" : "FAIL",
         order);
  exit(!ok);
}
