#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#define DURATION 200

int
main(int argc, char *argv[])
{
  int nice[2]={0, 0};
  int fd[2];

  if(argc == 2)
    nice[1]=atoi(argv[1]);

  if(pipe(fd)<0)
    exit(1);

  for(int i = 0; i < 2; i++){
    int pid = fork();

    if (pid < 0) {
      close(fd[0]);
      close(fd[1]);
      while (wait(0) >= 0);
      exit(1);
    }

    if(pid == 0){
      close(fd[1]);
      int start;
      if(read(fd[0], &start, sizeof(start)) != sizeof(start))
        exit(1);

      close(fd[0]);

      volatile uint work = 0;
      int count = 0;

      while(uptime() - start <DURATION){
        for(int j = 0; j < 10000; j++)
          work++;

        count++;
      }

      printf("pid=%d nice=%d count=%d\n",
             getpid(), nice[i], count);

      exit(0);
    }

    if(setnice(pid, nice[i]) < 0){
      printf("setnice failed\n");
      close(fd[0]);
      close(fd[1]);
      while (wait(0) >= 0);
      exit(1);
    }
  }

  close(fd[0]);

  int start[2];

  start[0] = uptime();
  start[1] = start[0];

  write(fd[1], start, sizeof(start));
  close(fd[1]);

  wait(0);
  wait(0);

  exit(0);
}
