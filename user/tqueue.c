#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int main(void) {
  // child1: busy-wait 500 ticks + pause 700 ticks = ~1200 ticks total
  int pid1 = fork();
  if (pid1 == 0) {
    setburst(getpid(), 2, 100);
    printf("child1 (burst=2) started\n");
    for (volatile long j = 0; j < 5000000000L; j++);
    printf("child1 pausing 70s (700 ticks)\n");
    pause(700);
    printf("child1 done\n");
    exit(0);
  }

  // child2-5: long busy-wait
  int bursts[4] = {2, 5, 8, 11};
  for (int i = 0; i < 4; i++) {
    int pid = fork();
    if (pid == 0) {
      setburst(getpid(), bursts[i], 100);
      printf("child%d (burst=%d) started\n", i+2, bursts[i]);
      for (volatile long j = 0; j < 100000000000L; j++);
      printf("child%d done\n", i+2);
      exit(0);
    }
  }

  for (int i = 0; i < 5; i++) wait(0);
  printf("parent: done\n");
  exit(0);
}
