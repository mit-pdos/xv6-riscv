#include "kernel/pinfo.h"
#include "kernel/param.h"
#include "user/user.h"

static struct pinfo procs[NPROC];

static const char *
state_name(int state)
{
  switch (state) {
  case PINFO_USED:     return "USED";
  case PINFO_SLEEPING: return "SLEEPING";
  case PINFO_RUNNABLE: return "RUNNABLE";
  case PINFO_RUNNING:  return "RUNNING";
  case PINFO_ZOMBIE:   return "ZOMBIE";
  default:            return "UNKNOWN";
  }
}

int
main(void)
{
  int count = getprocs(procs, NPROC);
  if (count < 0 || count > NPROC) {
    fprintf(2, "ps: getprocs failed\n");
    exit(1);
  }

  printf("PID\tPPID\tSTATE\t\tQUEUE\tWAIT\tBURST\tCONF\tSIZE\tNAME\n");
  for (int i = 0; i < count; i++) {
    struct pinfo *p = &procs[i];
    const char *state = state_name(p->state);
    p->name[sizeof(p->name) - 1] = 0;
    printf("%d\t%d\t%s%s%d\t%u\t%d\t%d\t%lu\t%s\n", p->pid, p->ppid,
           state, strlen(state) < 8 ? "\t\t" : "\t", p->queue_level,
           p->wait_ticks, p->burst_time, p->confidence, p->sz, p->name);
  }
  exit(0);
}
