#include "kernel/pinfo.h"
#include "kernel/param.h"
#include "user/user.h"

static struct pinfo procs[NPROC];

int
main(int argc, char **argv)
{
  if (argc != 2 || (strcmp(argv[1], "1") && strcmp(argv[1], "2"))) {
    fprintf(2, "usage: agelive <1 or 2, matching CPUS>\n");
    exit(1);
  }
  int cpus = atoi(argv[1]);
  int spawned = 0;
  for (; spawned < cpus; spawned++) {
    int pid = fork();
    if (pid < 0)
      break;
    if (pid == 0) {
      uint start = uptime();
      while ((uint)uptime() - start < MLFQ_AGING_TICKS + 100)
        ;
      exit(0);
    }
  }

  uint before = uptime();
  int target = spawned == cpus ? fork() : -1;
  if (target == 0) {
    int own_pid = getpid();
    int count = getprocs(procs, NPROC);
    for (int i = 0; count <= NPROC && i < count; i++) {
      if (procs[i].pid == own_pid) {
        printf("agelive: selected pid=%d queue=%d wait=%u\n",
               own_pid, procs[i].queue_level, procs[i].wait_ticks);
        exit(procs[i].queue_level != 2 || procs[i].wait_ticks != 0);
      }
    }
    exit(1);
  }
  if (target > 0) {
    spawned++;
    uint after = uptime();
    printf("agelive: target pid=%d fork_ticks=%u..%u\n", target, before, after);
  }

  int ok = target > 0;
  for (int i = 0; i < spawned; i++) {
    int status;
    if (wait(&status) < 0 || status != 0)
      ok = 0;
  }
  printf("agelive: %s (queue 2 dispatch and wait reset)\n", ok ? "PASS" : "FAIL");
  exit(!ok);
}
