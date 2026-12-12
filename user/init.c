// init: The initial user-level program

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/devices.h"
#include "user/user.h"
#include "kernel/fcntl.h"

char *argv[] = {"sh", 0};

static void
make_device(const char *name, short major, short minor)
{
  struct stat st;

  if (stat(name, &st) == 0) {
    if (st.type == T_DEVICE)
      return;
    fprintf(2, "init: %s is not a device\n", name);
    exit(1);
  }
  if (mknod(name, major, minor) < 0) {
    fprintf(2, "init: cannot create %s\n", name);
    exit(1);
  }
}

int
main(void)
{
  int pid, wpid;

  if (open("console", O_RDWR) < 0) {
    mknod("console", CONSOLE, 0);
    open("console", O_RDWR);
  }
  dup(0); // stdout
  dup(0); // stderr

  make_device("null", PSEUDO, DEV_NULL);
  make_device("zero", PSEUDO, DEV_ZERO);
  make_device("nullstat", PSEUDO, DEV_NULLSTAT);
  make_device("rtc", RTCDEV, 0);

  for (;;) {
    printf("init: starting sh\n");
    pid = fork();
    if (pid < 0) {
      printf("init: fork failed\n");
      exit(1);
    }
    if (pid == 0) {
      exec("sh", argv);
      printf("init: exec sh failed\n");
      exit(1);
    }

    for (;;) {
      // this call to wait() returns if the shell exits,
      // or if a parentless process exits.
      wpid = wait((int *)0);
      if (wpid == pid) {
        // the shell exited; restart it.
        break;
      } else if (wpid < 0) {
        printf("init: wait returned an error\n");
        exit(1);
      } else {
        // it was a parentless process; do nothing.
      }
    }
  }
}
