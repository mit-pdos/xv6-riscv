#include "kernel/types.h"
#include "kernel/pinfo.h"
#include "user/user.h"

int
main(void)
{
  int me = getpid();

  printf("setsjf(me, 5, 80)   -> %d (expect 0)\n", setsjf(me, 5, 80));
  printf("setsjf(me, 0, 80)   -> %d (expect -1, burst must be > 0)\n", setsjf(me, 0, 80));
  printf("setsjf(me, 5, 101)  -> %d (expect -1, confidence > 100)\n", setsjf(me, 5, 101));
  printf("setsjf(me, 5, -1)   -> %d (expect -1, confidence < 0)\n", setsjf(me, 5, -1));
  printf("setsjf(9999, 5, 50) -> %d (expect -1, no such pid)\n", setsjf(9999, 5, 50));

  static struct pinfo info[64];
  int n = getprocs(info, 64);
  for(int i = 0; i < n; i++){
    if(info[i].pid == me)
      printf("my burst=%d confidence=%d (expect 5 and 80)\n",
             info[i].burst, info[i].confidence);
  }
  exit(0);
}
