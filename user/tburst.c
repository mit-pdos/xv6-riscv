#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  int pid = fork();
  if (pid == 0) {
    int r = setburst(getpid(), 5, 80);
    printf("child: setburst returned %d\n", r);
    exit(0);
  }
  wait(0);
  printf("parent: done\n");
  exit(0);
}
