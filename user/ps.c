#include "kernel/types.h"
#include "kernel/pinfo.h"
#include "user/user.h"

#define MAXPROCS 64

static char *states[] = {
  "UNUSED", "USED", "SLEEPING", "RUNNABLE", "RUNNING", "ZOMBIE"
};

// print s, then spaces until w characters have been written
static void
pad(char *s, int w)
{
  int len = strlen(s);
  printf("%s", s);
  for(int i = len; i < w; i++)
    printf(" ");
}

// print integer v, then spaces until w characters have been written
static void
padint(int v, int w)
{
  char buf[16];
  char tmp[16];
  int i = 0, t = 0, neg = 0;

  if(v < 0){
    neg = 1;
    v = -v;
  }
  do {
    tmp[t++] = '0' + (v % 10);
    v /= 10;
  } while(v > 0);
  if(neg)
    buf[i++] = '-';
  while(t > 0)
    buf[i++] = tmp[--t];
  buf[i] = 0;
  pad(buf, w);
}

int
main(int argc, char *argv[])
{
  static struct pinfo info[MAXPROCS];
  int n = getprocs(info, MAXPROCS);

  if(n < 0){
    printf("ps: getprocs failed\n");
    exit(1);
  }

  pad("PID", 5);
  pad("PPID", 5);
  pad("STATE", 10);
  pad("SIZE", 7);
  pad("Q", 3);
  pad("WAIT", 6);
  pad("BURST", 6);
  pad("CONF", 5);
  printf("NAME\n");

  for(int i = 0; i < n; i++){
    char *s = "UNKNOWN";
    if(info[i].state >= 0 && info[i].state < 6)
      s = states[info[i].state];
    padint(info[i].pid, 5);
    padint(info[i].ppid, 5);
    pad(s, 10);
    padint((int)info[i].sz, 7);
    padint(info[i].qlevel, 3);
    padint(info[i].waittime, 6);
    padint(info[i].burst, 6);
    padint(info[i].confidence, 5);
    printf("%s\n", info[i].name);
  }
  exit(0);
}
