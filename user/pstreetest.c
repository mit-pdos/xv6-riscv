#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pstree.h"
#include "user/user.h"

#define MAXENTRIES 64
static struct pstree_entry entries[MAXENTRIES];

void
run_pstree(void)
{
  char *argv[2];
  int pid;

  argv[0] = "pstree";
  argv[1] = 0;

  pid = fork();
  if(pid < 0){
    printf("pstreetest: fork failed\n");
    exit(1);
  }
  if(pid == 0){
    exec("pstree", argv);
    printf("pstreetest: exec pstree failed\n");
    exit(1);
  }
  pause(2);
  wait(0);
}

int
main(int argc, char *argv[])
{
  int c1, c2, gc, p, cc, z;

  printf("=== TEST 1: parent with multiple children and a grandchild ===\n");
  printf("# forking c1 and c2, with a grandchild under c2; all pause so they stay alive for the snapshot\n");
  printf("\n");

  c1 = fork();
  if(c1 == 0){
    pause(20);
    exit(0);
  }

  c2 = fork();
  if(c2 == 0){
    gc = fork();
    if(gc == 0){
      pause(15);
      exit(0);
    }
    pause(20);
    wait(0);
    exit(0);
  }

  pause(5);
  run_pstree();

  wait(0);
  wait(0);
  printf("\n=== TEST 1: End ===\n");
  printf("\n");

  printf("=== TEST 2: parent exits before its child (orphan case) ===\n");
  printf("# p forks cc then exits immediately; cc should be reparented to init (ppid 1)\n");
  printf("\n");

  p = fork();
  if(p == 0){
    cc = fork();
    if(cc == 0){
      pause(25);
      exit(0);
    }
    exit(0);
  }
  wait(0);

  pause(5);
  printf("# snapshot just after the parent exited: orphan should show ppid 1\n");
  printf("\n");
  run_pstree();

  pause(25);
  printf("\n=== TEST 2: End ===\n");
  printf("\n");

  printf("=== TEST 3: process states (RUNNING/SLEEPING/ZOMBIE) ===\n");
  printf("# z exits immediately and becomes a ZOMBIE until reaped below\n");
  printf("\n");

  z = fork();
  if(z == 0){
    exit(0);  // exits immediately: becomes a ZOMBIE until reaped below
  }

  pause(5);  // give z time to exit and turn into a zombie
  printf("# snapshot: pid %d should show as ZOMBIE, others SLEEPING/RUNNING\n", z);
  printf("\n");
  run_pstree();

  wait(0);  // reap z
  printf("\n=== TEST 3: End ===\n");
  printf("\n");

  printf("=== TEST 4: incorrect case (negative max argument) ===\n");
  printf("# pstree(entries, -1) should be rejected by the kernel\n");
  printf("\n");
  {
    int r = pstree(entries, -1);
    if(r == -1)
      printf("pstree(entries, -1) correctly returned -1\n");
    else
      printf("FAIL: pstree(entries, -1) returned %d, expected -1\n", r);
  }
  printf("\n=== TEST 4: End ===\n");

  exit(0);
}
