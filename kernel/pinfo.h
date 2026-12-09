#ifndef _PINFO_H_
#define _PINFO_H_

struct pinfo {
  int pid;
  int ppid;
  int state;
  int qlevel;       // MLFQ queue (1..3)
  int waittime;     // ticks waited as RUNNABLE (aging)
  int burst;        // Time Burst (SJF)
  int confidence;   // Confidence 0..100 (SJF)
  uint64 sz;
  char name[16];
};

#endif
