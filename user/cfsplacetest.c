#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

void
burn(int duration)
{
  int start = uptime();
  volatile uint work = 0;

  while (uptime() - start < duration) {
    for (int i = 0; i < 10000; i++)
      work++;
  }
}

int
spawn_child(int fd[2])
{
  int pid = fork();

  if (pid == 0) {
    close(fd[1]);

    char ch;

    if (read(fd[0], &ch, 1) != 1)
      exit(1);

    close(fd[0]);

    burn(100);
    exit(0);
  }

  return pid;
}

int
main(void)
{
  int fd[2];

  if (pipe(fd) < 0)
    exit(1);

  int early = spawn_child(fd);

  if (early < 0)
    exit(1);

  printf("Stage 1: parent=%d early=%d\n",
         getpid(), early);

  burn(100);

  int late = spawn_child(fd);

  if (late < 0) {
    close(fd[0]);
    close(fd[1]);
    wait(0);
    exit(1);
  }

  printf("Stage 2: late=%d\n", late);

  burn(100);

  printf("Stage 3: waking both children\n");

  close(fd[0]);
  write(fd[1], "xx", 2);
  close(fd[1]);

  wait(0);
  wait(0);

  printf("Test finished\n");

  exit(0);
}
