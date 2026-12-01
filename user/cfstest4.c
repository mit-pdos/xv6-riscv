#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define DURATION 200
#define NCHILD 4

struct result{
  int pid;
  int nice;
  int count;
};

int
main(void)
{
  int nice[NCHILD] = {0, 0, 5, 5};
  int fd[2];
  int out[2];

  if (pipe(fd) < 0 || pipe(out) < 0)
    exit(1);

  for (int i = 0; i < NCHILD; i++) {
    int pid = fork();

    if(pid < 0){
      close(fd[0]);
      close(fd[1]);
      close(out[0]);
      close(out[1]);
      while (wait(0) >= 0);
      exit(1);
    }

    if(pid == 0){
      close(fd[1]);
      close(out[0]);

      int start;

      if(read(fd[0], &start, sizeof(start)) != sizeof(start))
        exit(1);

      close(fd[0]);

      volatile uint work = 0;
      int count = 0;

      while(uptime() - start < DURATION) {
        for(int j = 0; j < 10000; j++)
          work++;

        count++;
      }

      struct result r;

      r.pid = getpid();
      r.nice = nice[i];
      r.count = count;

      if(write(out[1], &r, sizeof(r)) != sizeof(r))
        exit(1);

      close(out[1]);
      exit(0);
    }

    if(setnice(pid, nice[i]) < 0) {
      printf("setnice failed\n");
      close(fd[0]);
      close(fd[1]);
      close(out[0]);
      close(out[1]);
      while (wait(0) >= 0);
      exit(1);
    }
  }

  close(fd[0]);
  close(out[1]);

  int start[NCHILD];
  int now = uptime();

  for(int i = 0; i < NCHILD; i++)
    start[i] = now;

  write(fd[1], start, sizeof(start));
  close(fd[1]);

  for(int i = 0; i < NCHILD; i++) {
    struct result r;

    if(read(out[0], &r, sizeof(r)) != sizeof(r)) {
      printf("Failed to receive result\n");
      break;
    }

    printf("pid=%d nice=%d count=%d\n",
           r.pid, r.nice, r.count);
  }

  close(out[0]);

  for(int i = 0; i < NCHILD; i++)
    wait(0);

  exit(0);
}
