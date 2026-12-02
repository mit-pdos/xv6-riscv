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
#ifdef SCHEDULER_MLFQ
  printf("PID   PPID  STATE       SIZE    QUEUE WAIT CONF BURST NAME\n");
  printf("----------------------------------------------------------------\n");
#else
  printf("PID   PPID  STATE       SIZE    NAME\n");
  printf("----------------------------------------------------\n");
#endif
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

#ifdef SCHEDULER_MLFQ
    int q_len = 1;
    int temp_q = procs[i].queue;
    while(temp_q > 0) { q_len++; temp_q /= 10; }
    printf("%d", procs[i].queue);
    print_spaces(6 - q_len);

    int wt_len = 1;
    int temp_wt = procs[i].wait_time;
    while(temp_wt > 0) { wt_len++; temp_wt /= 10; }
    printf("%d", procs[i].wait_time);
    print_spaces(5 - wt_len);

    int conf_len = 1;
    int temp_conf = procs[i].confidence;
    while(temp_conf > 0) { conf_len++; temp_conf /= 10; }
    printf("%d", procs[i].confidence);
    print_spaces(5 - conf_len);

    int burst_len = 1;
    int temp_burst = procs[i].burst_time;
    while(temp_burst > 0) { burst_len++; temp_burst /= 10; }
    printf("%d", procs[i].burst_time);
    print_spaces(6 - burst_len);
#endif

    printf("%s\n", procs[i].name);
  }
#ifdef SCHEDULER_MLFQ
  printf("----------------------------------------------------------------\n");
#else
  printf("----------------------------------------------------\n");
#endif
  exit(0);
}
