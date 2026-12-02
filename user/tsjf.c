#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int main(void) {
  int pid1 = fork();
  if (pid1 == 0) {
    setburst(getpid(), 2, 100);
    printf("child1 (burst=2) started\n");
    for (volatile long j = 0; j < 5000000000L; j++);  // 5 billion
    printf("child1 done\n");
    exit(0);
  }
  int pid2 = fork();
  if (pid2 == 0) {
    setburst(getpid(), 5, 100);
    printf("child2 (burst=5) started\n");
    for (volatile long j = 0; j < 100000000000L; j++);
    printf("child2 done\n");
    exit(0);
  }
  int pid3 = fork();
  if (pid3 == 0) {
    setburst(getpid(), 8, 100);
    printf("child3 (burst=8) started\n");
    for (volatile long j = 0; j < 100000000000L; j++);
    printf("child3 done\n");
    exit(0);
  }
  wait(0); wait(0); wait(0);
  printf("parent: done\n");
  exit(0);
}
