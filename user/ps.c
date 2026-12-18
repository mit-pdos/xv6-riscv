#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static char *
state_name(int state)
{
  switch (state) {
  case 1: return "USED";
  case 2: return "SLEEPING";
  case 3: return "RUNNABLE";
  case 4: return "RUNNING";
  case 5: return "ZOMBIE";
  default: return "UNKNOWN";
  }
}

int
main(void)
{
  struct procinfo info[MAX_PROC_INFO];
  int count = getprocs(info, MAX_PROC_INFO);
  if (count < 0) {
    fprintf(2, "ps: could not get process list\n");
    exit(1);
  }
  printf("PID\tSTATE\t\tNAME\n");
  for (int i = 0; i < count; i++)
    printf("%d\t%s\t%s\n", info[i].pid, state_name(info[i].state), info[i].name);
  exit(0);
}
