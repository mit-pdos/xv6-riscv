#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  int pid = fork();
  if (pid == 0) {
    for (volatile int i = 0; i < 5000000000; i++);
    exit(0);
  }
  printf("parent: busy-waiting in Q0\n");
  for (volatile int i = 0; i < 5000000000; i++);
  wait(0);
  printf("parent: done\n");
  exit(0);
}
