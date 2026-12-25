#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pstree.h"
#include "user/user.h"

#define MAXENTRIES 64

static struct pstree_entry entries[MAXENTRIES];
static int visited[MAXENTRIES];

// Must stay in the same order as enum procstate in kernel/proc.h.
static char *statename[] = {
  "UNUSED",
  "USED",
  "SLEEPING",
  "RUNNABLE",
  "RUNNING",
  "ZOMBIE",
};
#define NSTATES (int)(sizeof(statename) / sizeof(statename[0]))

char *
state_to_str(int state)
{
  if(state < 0 || state >= NSTATES)
    return "UNKNOWN";
  return statename[state];
}

int
find_index_by_pid(int n, int pid)
{
  int i;
  for(i = 0; i < n; i++)
    if(entries[i].pid == pid)
      return i;
  return -1;
}

void
print_subtree(int n, int idx, int depth)
{
  int i;

  if(idx < 0 || visited[idx])
    return;
  visited[idx] = 1;

  for(i = 0; i < depth; i++)
    printf("  ");
  printf("%d %s %s\n", entries[idx].pid, entries[idx].name,
         state_to_str(entries[idx].state));

  for(i = 0; i < n; i++){
    if(!visited[i] && i != idx && entries[i].ppid == entries[idx].pid)
      print_subtree(n, i, depth + 1);
  }
}

int
main(int argc, char *argv[])
{
  int n, i, root;

  n = pstree(entries, MAXENTRIES);
  if(n < 0){
    printf("pstree: failed to read the process table\n");
    exit(1);
  }
  if(n == 0){
    printf("pstree: no active processes\n");
    exit(0);
  }

  for(i = 0; i < n; i++)
    visited[i] = 0;

  root = -1;
  for(i = 0; i < n; i++){
    if(entries[i].ppid == 0){
      root = i;
      break;
    }
  }
  if(root < 0){
    root = 0;
    for(i = 1; i < n; i++)
      if(entries[i].pid < entries[root].pid)
        root = i;
  }

  print_subtree(n, root, 0);

  for(i = 0; i < n; i++){
    if(!visited[i] && find_index_by_pid(n, entries[i].ppid) < 0)
      print_subtree(n, i, 1);
  }

  for(i = 0; i < n; i++){
    if(!visited[i])
      print_subtree(n, i, 1);
  }

  exit(0);
}
