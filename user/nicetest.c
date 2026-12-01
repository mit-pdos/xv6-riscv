#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  int pid = getpid();

  int tests[][3] = {
    {pid,-20,0},
    {pid,19,0},
    {pid,0,0},
    {pid,-21,-1},
    {pid,20,-1},
    {0,0,-1},
    {-1,0,-1}
  };

  int failed = 0;

  for(int i=0; i<7; i++){
    int result = setnice(tests[i][0], tests[i][1]);

    printf("pid=%d nice=%d result=%d: %s\n",
           tests[i][0], tests[i][1], result,
           result == tests[i][2] ? "PASS" : "FAIL");

    if(result != tests[i][2])
      failed++;
  }

  exit(failed != 0);
}
