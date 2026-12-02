#include "kernel/pinfo.h"
#include "kernel/param.h"
#include "user/user.h"

#define CHILDREN 3

static struct pinfo procs[NPROC];

static const char *
check_procs(int parent, int *children)
{
  int count = getprocs(procs, NPROC);
  if (count < CHILDREN + 1 || count > NPROC)
    return "unexpected process count";

  for (int i = 0; i < count; i++) {
    if (procs[i].state == PINFO_UNUSED)
      return "snapshot contains an unused slot";
  }
  for (int i = 0; i < CHILDREN; i++) {
    int j;
    for (j = 0; j < count; j++) {
      if (procs[j].pid == children[i])
        break;
    }
    if (j == count || procs[j].ppid != parent)
      return "missing child or incorrect PPID";
  }

  struct pinfo limited[2] = {0};
  limited[1].pid = -1;
  if (getprocs(limited, 1) != 1 || limited[0].pid <= 0 ||
      limited[1].pid != -1)
    return "max=1 did not limit the result to one record";
  if (getprocs(procs, 0) != 0 || getprocs(procs, -1) != -1)
    return "unexpected result for zero or negative max";
  return 0;
}

int
main(void)
{
  int hold[2], children[CHILDREN];
  int spawned = 0, parent = getpid();
  const char *error = 0;

  if (pipe(hold) < 0) {
    fprintf(2, "procstest: pipe failed\n");
    exit(1);
  }

  for (; spawned < CHILDREN; spawned++) {
    int pid = fork();
    if (pid < 0) {
      error = "fork failed";
      break;
    }
    if (pid == 0) {
      char byte;
      close(hold[1]);
      int result = read(hold[0], &byte, 1);
      close(hold[0]);
      exit(result == 0 ? 0 : 1);
    }
    children[spawned] = pid;
  }

  close(hold[0]);
  // Keep the children alive until the snapshot checks finish.
  if (!error)
    error = check_procs(parent, children);
  close(hold[1]);
  for (int i = 0; i < spawned; i++) {
    int status;
    if ((wait(&status) < 0 || status != 0) && !error)
      error = "child did not exit cleanly";
  }

  if (error) {
    fprintf(2, "procstest: %s\n", error);
    exit(1);
  }
  printf("procstest: PASS\n");
  exit(0);
}
