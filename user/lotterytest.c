// lotterytest: show that the lottery scheduler gives each process a
// share of the CPU proportional to its number of tickets.
//
// Usage:
//   lotterytest                  run the default experiments
//   lotterytest W t1 t2 ...      run one experiment for W ticks with
//                                children holding t1, t2, ... tickets
//
// Each experiment forks one CPU-bound child per ticket value. The
// children wait on a pipe so they all start at the same time, call
// settickets() and then spin forever. The parent lets them compete for
// a fixed window of timer ticks, kills them, and reads each child's
// measured CPU time with waitstats() (Milestone 2 infrastructure).
// It then prints the measured CPU share next to the expected share
// tickets / total tickets.
//
// Run with one CPU:  make qemu CPUS=1

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/procstats.h"
#include "user/user.h"

#define MAXCHILD 8
#define PARENT_TICKETS 1000 // parent wakes promptly to end the window

static volatile uint64 sink;

// Burn CPU until killed.
static void
spin(void)
{
  uint64 i = 0;
  for (;;)
    sink += i++;
}

// Print x / 10 with one decimal place, e.g. 503 -> "50.3".
static void
print_tenths(uint64 x)
{
  printf("%ld.%ld", x / 10, x % 10);
}

static void
experiment(int window, int n, int *tickets)
{
  int pids[MAXCHILD];
  uint64 cpu[MAXCHILD];
  uint64 disp[MAXCHILD];
  int fds[2];
  int i, j;
  char c;

  printf("\n=== %d children, tickets", n);
  for (i = 0; i < n; i++)
    printf(" %d", tickets[i]);
  printf(", window %d ticks ===\n", window);

  if (pipe(fds) < 0) {
    printf("pipe failed\n");
    exit(1);
  }

  for (i = 0; i < n; i++) {
    pids[i] = fork();
    if (pids[i] < 0) {
      printf("fork failed\n");
      exit(1);
    }
    if (pids[i] == 0) {
      close(fds[1]);
      if (settickets(tickets[i]) < 0) {
        printf("settickets(%d) failed\n", tickets[i]);
        exit(1);
      }
      // Wait for the start signal (parent closes the pipe).
      read(fds[0], &c, 1);
      close(fds[0]);
      spin();
    }
  }

  // Start every child at once, then let them compete.
  close(fds[0]);
  close(fds[1]);
  pause(window);

  for (i = 0; i < n; i++)
    kill(pids[i]);

  // Collect the CPU time of every child.
  for (i = 0; i < n; i++) {
    struct proc_stats st;
    int pid = waitstats(&st);
    if (pid < 0) {
      printf("waitstats failed\n");
      exit(1);
    }
    for (j = 0; j < n; j++) {
      if (pids[j] == pid) {
        cpu[j] = st.running_time;
        disp[j] = st.dispatches;
      }
    }
  }

  uint64 total_cpu = 0, total_tickets = 0;
  for (i = 0; i < n; i++) {
    total_cpu += cpu[i];
    total_tickets += tickets[i];
  }
  if (total_cpu == 0)
    total_cpu = 1;

  printf("PID  TICKETS  CPU_TIME   DISP  EXPECTED%%  ACTUAL%%\n");
  for (i = 0; i < n; i++) {
    printf("%d    %d       %ld   %ld   ", pids[i], tickets[i], cpu[i], disp[i]);
    print_tenths(tickets[i] * 1000 / total_tickets);
    printf("      ");
    print_tenths(cpu[i] * 1000 / total_cpu);
    printf("\n");
  }

  // CPU time of each child relative to the child with the fewest
  // tickets, so a 3:2:1 allocation should print roughly 3.0 : 2.0 : 1.0.
  int min = 0;
  for (i = 1; i < n; i++)
    if (tickets[i] < tickets[min])
      min = i;
  printf("measured CPU ratio:");
  for (i = 0; i < n; i++) {
    printf(" ");
    print_tenths(cpu[min] ? cpu[i] * 10 / cpu[min] : 0);
  }
  printf("  (expected");
  for (i = 0; i < n; i++) {
    printf(" ");
    print_tenths(tickets[i] * 10 / tickets[min]);
  }
  printf(")\n");
}

static void
check_settickets(void)
{
  printf("settickets(0) = %d, settickets(-5) = %d (both should be -1)\n",
         settickets(0), settickets(-5));
}

int
main(int argc, char *argv[])
{
  int tickets[MAXCHILD];
  int i, n;

  if (settickets(PARENT_TICKETS) < 0) {
    printf("settickets failed\n");
    exit(1);
  }

  if (argc >= 3) {
    n = argc - 2;
    if (n > MAXCHILD)
      n = MAXCHILD;
    for (i = 0; i < n; i++) {
      tickets[i] = atoi(argv[i + 2]);
      if (tickets[i] < 1) {
        printf("tickets must be >= 1\n");
        exit(1);
      }
    }
    experiment(atoi(argv[1]), n, tickets);
    exit(0);
  }

  check_settickets();

  // Experiment 1: 3:2:1 ticket ratio.
  tickets[0] = 30; tickets[1] = 20; tickets[2] = 10;
  experiment(200, 3, tickets);

  // Experiment 2: equal tickets should give equal shares.
  tickets[0] = 10; tickets[1] = 10; tickets[2] = 10;
  experiment(200, 3, tickets);

  // Experiment 3: a large imbalance (4:1) between two processes.
  tickets[0] = 80; tickets[1] = 20;
  experiment(200, 2, tickets);

  exit(0);
}
