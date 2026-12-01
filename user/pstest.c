#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  int p[2];
  pipe(p);
  char c;

  int pid1 = fork();
  if(pid1 == 0){
    read(p[0], &c, 1);
    exit(0);
  }

  int pid2 = fork();
  if(pid2 == 0){
    read(p[0], &c, 1);
    exit(0);
  }

  int pid3 = fork();
  if(pid3 == 0){
    while(1) {
    }
    exit(0);
  }

  pause(20);
  char *args[] = {"ps", 0};
  exec("ps", args);

  exit(1);
}
