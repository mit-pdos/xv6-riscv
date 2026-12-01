#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  uint64 count_before;
  uint64 count_after;
  uint64 time_before;
  uint64 time_after;

  printf("============================\n");
  printf("KStats+ Sleep Monitor\n");
  printf("============================\n");
  printf("Process ID: %d\n", getpid());

  printf("Testing sleep operations...\n");

  count_before = sleepstats(0);
  time_before = sleepstats(1);

  if (count_before == (uint64)-1 ||
      time_before == (uint64)-1) {
    printf("Sleep statistics syscall failed.\n");
    exit(1);
  }

  pause(10);
  pause(10);
  pause(10);

  count_after = sleepstats(0);
  time_after = sleepstats(1);

  if (count_after == (uint64)-1 ||
      time_after == (uint64)-1) {
    printf("Sleep statistics syscall failed.\n");
    exit(1);
  }

  printf("\nSleep Statistics:\n");
  printf("----------------------------\n");

  printf("Sleep Count: %llu\n",
         (unsigned long long)(count_after - count_before));

  printf("Sleep Duration: %llu\n",
         (unsigned long long)(time_after - time_before));

  printf("Unit: Hardware time ticks\n");
  printf("============================\n");

  exit(0);
}
