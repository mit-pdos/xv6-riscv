#include "kernel/types.h"
#include "kernel/riscv.h"
#include "user/user.h"

#define PGSIZE           4096
#define CHK(m, got, exp) printf("[%s] %s\n", (got) == (exp) ? "OK" : "FAIL", m)

volatile int g_var = 42;

int
main(void)
{
  volatile int s_var = 10, s_arr[8];
  s_arr[0] = 1;

  printf("\n[1] Start\n");
  ppage_info();

  int hsz = 3 * PGSIZE;
  volatile char *heap = (volatile char *)malloc(hsz);
  if (!heap)
    exit(1);
  for (int i = 0; i < hsz; i += PGSIZE)
    heap[i] = 1;

  printf("\n[2] After malloc (heap=%p)\n", (void *)heap);
  ppage_info();

  printf("\n[3] Clear A|D\n");
  CHK("clear global", pgclear((void *)&g_var, sizeof(g_var), PTE_A | PTE_D), 0);
  CHK("clear stack", pgclear((void *)&s_var, sizeof(s_var), PTE_A | PTE_D), 0);
  CHK("clear s_arr", pgclear((void *)s_arr, sizeof(s_arr), PTE_A | PTE_D), 0);
  CHK("clear heap", pgclear((void *)heap, hsz, PTE_A | PTE_D), 0);

  CHK("after clear", pgaccess((void *)heap, hsz, PTE_A | PTE_D), 0);
  ppage_info();

  printf("\n[4] After read (expect A)\n");
  volatile int tmp = g_var + s_var + s_arr[0] + heap[PGSIZE];
  (void)tmp;
  CHK("after read A", pgaccess((void *)heap, hsz, PTE_A), 1);
  CHK("after read D", pgaccess((void *)heap, hsz, PTE_D), 0);
  ppage_info();

  printf("\n[5] After write (expect A, D)\n");
  g_var = 100;
  s_var = 20;
  s_arr[0] = 9;
  heap[2 * PGSIZE] = 99;
  CHK("after write D", pgaccess((void *)heap, hsz, PTE_D), 1);
  ppage_info();

  printf("\n[6] Cross-page & errors\n");
  uint64 bound = ((uint64)heap + 2 * PGSIZE) & ~(uint64)(PGSIZE - 1);
  CHK("cross-page", pgclear((void *)(bound - 100), 200, PTE_A | PTE_D), 0);
  CHK("flags == 0", pgclear((void *)heap, 64, 0), -1);
  CHK("bad flags", pgclear((void *)heap, 64, PTE_A | (1L << 1)), -1);
  CHK("neg len", pgclear((void *)heap, -1, PTE_A), -1);
  CHK("unmapped", pgclear((void *)0x10000000L, 64, PTE_A), -1);
  CHK("out-of-bound", pgclear((char *)sbrk(0) - 16, PGSIZE, PTE_A | PTE_D), -1);

  volatile char *buf = (volatile char *)(bound - 100);
  buf[100] = 42;

  CHK("first page D", pgaccess((void *)buf, 100, PTE_D), 0);
  CHK("second page D", pgaccess((void *)(buf + 100), 100, PTE_D), 1);
  CHK("both pages D", pgaccess((void *)buf, 200, PTE_D), 1);

  CHK("access bad flags", pgaccess((void *)heap, 64, PTE_W), -1);
  CHK("access neg len", pgaccess((void *)heap, -1, PTE_A), -1);
  CHK("access out-of-bound", pgaccess(sbrk(0) - 16, 32, PTE_A), -1);

  printf("\n[7] After free\n");
  free((void *)heap);
  ppage_info();

  exit(0);
}
