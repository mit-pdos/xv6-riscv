
#include "kernel/types.h"
#include "user/user.h"

int fpu_context_test(int role);

int
main(void)
{
  int pid;
  int status = 0;

  printf("FPU Demo: Parent and Child register preservation\n");

  pid = fork();

  if (pid < 0) {
    printf("fputest: fork failed\n");
    exit(1);
  }

  if (pid == 0) {
    printf("[CHILD] Loading F0=9.5, F10=10.0\n");

    if (fpu_context_test(1) == 0) {
      printf("[CHILD] FPU register verification FAILED\n");
      exit(1);
    }

    printf("[CHILD] FPU registers preserved successfully\n");
    exit(0);
  }

  printf("[PARENT] Loading F0=1.25, F10=2.375\n");

  if (fpu_context_test(0) == 0) {
    printf("[PARENT] FPU register verification FAILED\n");
    wait(&status);
    exit(1);
  }

  printf("[PARENT] FPU registers preserved successfully\n");

  if (wait(&status) < 0 || status != 0) {
    printf("fputest: child failed\n");
    exit(1);
  }

  printf("fputest: parent/child FPU context test passed\n");
  exit(0);
}
