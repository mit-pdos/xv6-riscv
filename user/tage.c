#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  int pid1 = fork();
  if (pid1 == 0) {
    printf("child1: busy-waiting in Q2\n");
    for (volatile int i = 0; i < 3000000000; i++);
    printf("child1: done\n");
    exit(0);
  }
  int pid2 = fork();
  if (pid2 == 0) {
    printf("child2: busy-waiting in Q2\n");
    for (volatile int i = 0; i < 3000000000; i++);
    printf("child2: done\n");
    exit(0);
  }
  wait(0);
  wait(0);
  printf("parent: done\n");
  exit(0);
}
