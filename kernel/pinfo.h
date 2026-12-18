#ifndef PINFO_H
#define PINFO_H

struct pinfo {
    int pid;
    int queue_level;
    int nice_value;
    int total_cpu_ticks;
    int slice_ticks;
};

#endif
