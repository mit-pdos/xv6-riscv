#ifndef SYSINFO_H
#define SYSINFO_H

// Information returned by the sysinfo system call.
struct sysinfo_data {
  uint64 freemem;  // Free physical memory in bytes.
  int nproc;       // Number of active processes.
};

#endif
