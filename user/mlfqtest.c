#include "kernel/pinfo.h"
#include "kernel/param.h"
#include "user/user.h"

static struct pinfo procs[NPROC];

int
main(void)
{
  int hold[2];
  if (pipe(hold) < 0) {
    fprintf(2, "mlfqtest: pipe failed\n");
    exit(1);
  }
  int child = fork();
  if (child < 0) {
    close(hold[0]);
    close(hold[1]);
    fprintf(2, "mlfqtest: fork failed\n");
    exit(1);
  }
  if (child == 0) {
    char byte;
    close(hold[1]);
    int result = read(hold[0], &byte, 1);
    close(hold[0]);
    exit(result == 0 ? 0 : 1);
  }

  close(hold[0]);
  // Give the child time to block on the pipe before sampling it.
  pause(5);
  int count = getprocs(procs, NPROC);
  int ok = 0;
  for (int i = 0; count <= NPROC && i < count; i++) {
    struct pinfo *p = &procs[i];
    if (p->pid == child) {
      ok = p->queue_level == 3 && p->state == PINFO_SLEEPING &&
           p->wait_ticks == 0 && p->burst_time == 2 && p->confidence == 50;
      break;
    }
  }

  close(hold[1]);
  int status;
  if (wait(&status) != child || status != 0 || !ok) {
    fprintf(2, "mlfqtest: sleeping child or scheduler defaults check failed\n");
    exit(1);
  }
  printf("mlfqtest: PASS (initial values and sleeping child)\n");
  exit(0);
}
