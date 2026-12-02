#ifndef XV6_PINFO_H
#define XV6_PINFO_H

#include "types.h"

// Values exposed to user programs through pinfo.state.
enum pinfo_state {
  PINFO_UNUSED = 0,
  PINFO_USED = 1,
  PINFO_SLEEPING = 2,
  PINFO_RUNNABLE = 3,
  PINFO_RUNNING = 4,
  PINFO_ZOMBIE = 5,
};

struct pinfo {
  int pid;
  int ppid;  // 0 if there is no parent.
  int state; // An enum pinfo_state value.
  int queue_level; // MLFQ priority (1 is highest).
  uint wait_ticks;
  int burst_time;
  int confidence;
  uint64 sz; // Process size in bytes.
  char name[16];
};

#endif
