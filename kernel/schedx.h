#ifndef KERNEL_SCHEDX_H
#define KERNEL_SCHEDX_H

// SchedX shared scheduling policy identifiers, bounds, and user/kernel
// interface structures. Safe to include from both kernel and user code.

// Scheduling policy identifiers
#define SCHED_RR       0 // Configurable Round Robin (boot baseline)
#define SCHED_FCFS     1 // First Come First Served
#define SCHED_PRIORITY 2 // Priority-Based CPU Scheduling
#define SCHED_MLFQ     3 // Multilevel Feedback Queue Scheduling
#define SCHED_MAX      3

// Priority bounds and defaults (lower value = higher priority)
#define PRIO_MIN     0
#define PRIO_MAX     31
#define PRIO_DEFAULT 15

// Configurable Round Robin bounds and default (in timer ticks)
#define RR_QUANTUM_MIN     1
#define RR_QUANTUM_MAX     100
#define RR_QUANTUM_DEFAULT 1

// Dynamic Priority Aging bounds and defaults (in timer ticks)
#define AGING_INTERVAL_MIN     1
#define AGING_INTERVAL_MAX     1000
#define AGING_INTERVAL_DEFAULT 10

// Multilevel Feedback Queue parameters
#define MLFQ_LEVELS        4
#define MLFQ_BOOST_MIN     10
#define MLFQ_BOOST_MAX     1000
#define MLFQ_BOOST_DEFAULT 50

// Resource limit termination reason codes
#define LIMIT_NONE 0
#define LIMIT_CPU  1

// Active scheduler configuration snapshot
struct sched_config {
  int policy;
  int rr_quantum;
  int aging_enabled;
  int aging_interval;
  int mlfq_boost_ticks;
  int mlfq_quanta[MLFQ_LEVELS];
};

// Historical per-process performance metrics (returned by waitx)
struct proc_metrics {
  uint ctime;          // Creation tick
  int first_run_tick;  // First dispatch tick (-1 if never run)
  uint etime;          // Exit tick
  uint rtime;          // Total ticks in RUNNING state
  uint wtime;          // Total ticks in RUNNABLE state
  uint stime;          // Total ticks in SLEEPING state
  uint ctx_switches;   // Total scheduler dispatches
  int limit_killed;    // LIMIT_NONE or LIMIT_CPU
};

// Active process snapshot (returned by getprocinfo)
struct proc_info {
  int pid;
  int ppid;
  int state;
  char name[16];
  int base_prio;
  int eff_prio;
  int mlfq_level;
  uint ctime;
  int first_run_tick;
  uint etime;
  uint rtime;
  uint wtime;
  uint stime;
  uint ctx_switches;
  uint64 sz;
  uint cpu_limit;
  uint64 mem_limit;
};

// System-wide scheduler and CPU utilization statistics (returned by getschedstats)
struct sched_stats {
  struct sched_config cfg;
  uint total_ticks;
  int ncpus;
  uint cpu_busy_ticks[NCPU];
  uint cpu_idle_ticks[NCPU];
  uint total_ctx_switches;
};

#endif // KERNEL_SCHEDX_H
