#ifndef PROCINFO_H
#define PROCINFO_H

#define MAX_PROC_INFO 64
#define PROC_NAME_LEN 16

// A safe snapshot of one process for the user-level ps command.
struct procinfo {
  int pid;
  int state;
  char name[PROC_NAME_LEN];
};

#endif
