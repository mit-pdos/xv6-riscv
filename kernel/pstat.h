// Statistics of one process, filled in by procstat().
struct pstat {
  int pid;
  int priority; // 0 = highest, 10 = lowest
  int rtime;    // timer ticks spent running
  int nsched;   // times picked by the scheduler
  int now;      // time since boot, in milliseconds
};
