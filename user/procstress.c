#include "kernel/param.h"
#include "user/user.h"

#define WORKERS 16
#define PAGE 4096

static struct pinfo rows[NPROC];

static void
worker(int gate)
{
  char byte;
  if (read(gate, &byte, 1) != 0)
    exit(1);
  close(gate);
  for (int i = 0; i < 80; i++) {
    if (sbrk(PAGE) == SBRK_ERROR || sbrklazy(PAGE) == SBRK_ERROR ||
        sbrk(-2 * PAGE) == SBRK_ERROR)
      exit(1);
  }
  // sync never resizes its image, so every snapshot of it must agree.
  exec("sync", (char *[]){"sync", 0});
  exit(1);
}

int
main(void)
{
  int gate[2], spawned = 0, parent = getpid();
  uint64 base = (uint64)sbrk(0), sync_size = 0;
  if (pipe(gate) < 0)
    exit(1);
  for (; spawned < WORKERS; spawned++) {
    int pid = fork();
    if (pid < 0)
      break;
    if (pid == 0) {
      close(gate[1]);
      worker(gate[0]);
    }
  }
  close(gate[0]);
  close(gate[1]);

  int ok = spawned == WORKERS;
  uint start = uptime();
  for (int sample = 0; ok; sample++) {
    int count = getprocs(rows, NPROC), seen = 0, finished = 0;
    for (int i = 0; i < count && i < NPROC; i++) {
      struct pinfo *p = &rows[i];
      if (p->ppid != parent)
        continue;
      seen++;
      if (strcmp(p->name, "procstress") == 0) {
        if (p->sz != base && p->sz != base + PAGE && p->sz != base + 2 * PAGE)
          ok = 0;
      } else if (strcmp(p->name, "sync") == 0) {
        if (sync_size == 0)
          sync_size = p->sz;
        if (p->sz == 0 || p->sz != sync_size)
          ok = 0;
        if (p->state == PINFO_ZOMBIE)
          finished++;
      } else {
        ok = 0;
      }
    }
    if (seen != spawned || count > NPROC || (uint)uptime() - start > 300)
      ok = 0;
    if (finished == spawned)
      break;
    // Let workers progress when running this test on a single FCFS CPU.
    if (sample % 128 == 127)
      pause(1);
  }
  for (int i = 0; i < spawned; i++) {
    int status;
    if (wait(&status) < 0 || status != 0)
      ok = 0;
  }
  printf("procstress: %s (%d workers)\n", ok ? "PASS" : "FAIL", spawned);
  exit(!ok);
}
