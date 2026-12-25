#ifndef _PSTREE_H_
#define _PSTREE_H_

// state is the raw enum procstate value from kernel/proc.h at snapshot time:
//   0=UNUSED 1=USED 2=SLEEPING 3=RUNNABLE 4=RUNNING 5=ZOMBIE

struct pstree_entry {
  int pid;
  int ppid;
  int state;
  char name[16];
};

#endif

