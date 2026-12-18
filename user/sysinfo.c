#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  struct sysinfo_data info;
  if (sysinfo(&info) < 0) {
    fprintf(2, "sysinfo: failed to get system information\n");
    exit(1);
  }
  printf("Free memory: %lu bytes\n", info.freemem);
  printf("Active processes: %d\n", info.nproc);
  exit(0);
}
