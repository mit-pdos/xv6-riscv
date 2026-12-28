#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
cpuwork(int units)
{
  volatile uint value = 1;

  for (int u = 0; u < units; u++)
    for (int j = 0; j < 1000000; j++)
      value = value * 1664525U + 1013904223U;
}

int
main(int argc, char *argv[])
{
  int base = argc == 2 ? atoi(argv[1]) : 100;
  int gate[2];
  int pid[3];
  int factor[3] = {1, 2, 4};

  if (argc > 2 || base < 1 || base > 10000) {
    fprintf(2, "uso: mlfqtest [base entre 1 y 10000]\n");
    exit(1);
  }

  if (pipe(gate) < 0) {
    fprintf(2, "mlfqtest: error al crear tuberia\n");
    exit(1);
  }

  int created = 0;
  for (int i = 0; i < 3; i++) {
    int child = fork();
    if (child < 0)
      break;
    if (child == 0) {
      char token;
      close(gate[1]);
      if (read(gate[0], &token, 1) != 1)
        exit(1);
      close(gate[0]);
      cpuwork(base * factor[i]);
      exit(0);
    }
    pid[created++] = child;
  }
  close(gate[0]);

  if (created != 3) {
    fprintf(2, "mlfqtest: no se crearon los tres hijos\n");
    close(gate[1]);
    for (int i = 0; i < created; i++)
      wait(0);
    exit(1);
  }

  for (int i = 0; i < 3; i++)
    printf("trabajo=%d pid=%d unidades=%d\n", i + 1, pid[i], base * factor[i]);

  if (write(gate[1], "xxx", 3) != 3) {
    fprintf(2, "mlfqtest: error al liberar hijos\n");
    close(gate[1]);
    for (int i = 0; i < 3; i++)
      wait(0);
    exit(1);
  }
  close(gate[1]);

  for (int i = 0; i < 3; i++)
    wait(0);
  exit(0);
}
