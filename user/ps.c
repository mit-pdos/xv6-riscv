#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

void print_spaces(int count) {
  for(int i = 0; i < count; i++) {
    printf(" ");
  }
}

int main(int argc,char *argv[]){
  struct pinfo procs[64];
  int n=getprocs(procs,64);
  if(n<0){
    printf("getprocs failed\n");
    exit(1);
  }
  printf("PID   PPID  STATE       SIZE    NAME\n");
  printf("----------------------------------------------------\n");
  for(int i=0;i<n;i++){
    char* state;
    switch(procs[i].state){
      case 0: state= "UNUSED"; break;
      case 1: state= "USED"; break;
      case 2: state= "SLEEPING"; break;
      case 3: state= "RUNNABLE"; break;
      case 4: state= "RUNNING"; break;
      case 5: state= "ZOMBIE"; break;
      default: state= "UNKNOWN"; break;
    }

    int pid_len = 0;
    int temp_pid = procs[i].pid;
    if(temp_pid == 0) pid_len = 1;
    while(temp_pid > 0) { pid_len++; temp_pid /= 10; }
    
    int ppid_len = 0;
    int temp_ppid = procs[i].ppid;
    if(temp_ppid == 0) ppid_len = 1;
    while(temp_ppid > 0) { ppid_len++; temp_ppid /= 10; }

    int sz_len = 0;
    uint64 temp_sz = procs[i].sz;
    if(temp_sz == 0) sz_len = 1;
    while(temp_sz > 0) { sz_len++; temp_sz /= 10; }

    printf("%d", procs[i].pid);
    print_spaces(6 - pid_len);

    printf("%d", procs[i].ppid);
    print_spaces(6 - ppid_len);

    printf("%s", state);
    print_spaces(12 - strlen(state));

    printf("%ld", procs[i].sz);
    print_spaces(8 - sz_len);

    printf("%s\n", procs[i].name);
  }
  printf("----------------------------------------------------\n");
  exit(0);
}
