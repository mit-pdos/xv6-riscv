#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  int pid = getpid();
  int result;

  printf("Process PID: %d\n", pid);

  // Test a valid nice value.
  result = setnice(pid, -5);

  if (result == 0)
    printf("setnice(-5): SUCCESS\n");
  else
    printf("setnice(-5): FAILED\n");

  // Test an invalid nice value.
  result = setnice(pid, 20);

  if (result == -1)
    printf("setnice(20): SUCCESS (invalid value rejected)\n");
  else
    printf("setnice(20): FAILED\n");

  exit(0);
}
