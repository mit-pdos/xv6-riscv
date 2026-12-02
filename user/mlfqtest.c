
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

#define NCHILD 5
#define AGING_TIME 850
#define SHORT_WORK 25

int main(void)
{
    int bursts[NCHILD] = {10, 1, 5, 8, 12};
    int created = 0;

    printf("\n========== MLFQ COMPREHENSIVE TEST ==========\n");

    printf("Shell should be in Q0.\n");
    printf("Run ps or press Ctrl+P to inspect process queues.\n\n");

    for (int i = 0; i < NCHILD; i++) {
        int pid = fork();

        if (pid < 0) {
            printf("Fork failed for child %d\n", i);
            continue;
        }

        if (pid == 0) {
            int burst;
            int start;
            int duration;

            burst = bursts[i];

            printf("Child %d created: PID=%d Burst=%d\n",
                   i + 1, getpid(), burst);

            start = uptime();

            if (i == 0 || i == 1)
                duration = AGING_TIME;
            else
                duration = SHORT_WORK;

            printf("Child %d STARTED\n", i + 1);

            while (uptime() - start < duration) {
                // CPU-bound workload
            }

            printf("Child %d FINISHED\n", i + 1);
            exit(0);
        }

        created++;

        if (setburst(pid, bursts[i], 100) < 0) {
            printf("setburst failed for PID %d\n", pid);
        }

        printf("Created child PID=%d Burst=%d\n",
               pid, bursts[i]);
    }

    printf("\nAll children created.\n");
    printf("Observe queues using Ctrl+P.\n");
    printf("Expected: Q2 -> Q1 -> Q0 through aging.\n\n");

    for (int i = 0; i < created; i++) {
        wait(0);
    }

    printf("\n========== MLFQ TEST FINISHED ==========\n");

    exit(0);
}
