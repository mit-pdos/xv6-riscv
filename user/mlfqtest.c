
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pinfo.h"
#include "user/user.h"
// Test 1: Check normal nice value.
void
test_normal_nice(void)
{
    printf("\nTest 1: Normal nice value\n");

    if(setnice(0) == 0)
        printf("PASS: setnice(0)\n");
    else
        printf("FAIL: setnice(0)\n");
}

// Test 2: Check positive nice value.
void
test_positive_nice(void)
{
    printf("\nTest 2: Positive nice value\n");

    if(setnice(2) == 0)
        printf("PASS: setnice(2)\n");
    else
        printf("FAIL: setnice(2)\n");
}

// Test 3: Check negative nice value.
void
test_negative_nice(void)
{
    printf("\nTest 3: Negative nice value\n");

    if(setnice(-2) == 0)
        printf("PASS: setnice(-2)\n");
    else
        printf("FAIL: setnice(-2)\n");
}

// Test 4: Check invalid nice values.
void
test_invalid_nice(void)
{
    printf("\nTest 4: Invalid nice value\n");

    if(setnice(5) == -1)
        printf("PASS: Invalid positive value rejected\n");
    else
        printf("FAIL: Invalid positive value accepted\n");

    if(setnice(-5) == -1)
        printf("PASS: Invalid negative value rejected\n");
    else
        printf("FAIL: Invalid negative value accepted\n");
}

// Test 5: Check CPU scheduling using child processes.
void
test_process_scheduling(void)
{
    printf("\nTest 5: Process scheduling\n");

    int pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        return;
    }

    if(pid == 0) {
        setnice(1);

        printf("Child process running\n");

        volatile int count;
        for(count = 0; count < 10000000; count++) {
            // CPU workload
        }

        printf("Child process finished\n");
        exit(0);
    }
    else {
        setnice(-1);

        printf("Parent process running\n");

        volatile int count;
        for(count = 0; count < 10000000; count++) {
            // CPU workload
        }

        wait(0);
        printf("Parent: child process completed\n");
    }
}
// Test 6: Check process scheduling information.
void
test_getpinfo(void)
{
    struct pinfo info;

    printf("\nTest 6: Get process information\n");

    if(getpinfo(&info) == 0) {
        printf("PASS: getpinfo() successful\n");
        printf("PID: %d\n", info.pid);
        printf("Queue Level: %d\n", info.queue_level);
        printf("Nice Value: %d\n", info.nice_value);
        printf("Total CPU Ticks: %d\n", info.total_cpu_ticks);
        printf("Slice Ticks: %d\n", info.slice_ticks);
    } else {
        printf("FAIL: getpinfo()\n");
    }
}
// Test 7: Check MLFQ queue demotion.
void
test_queue_demotion(void)
{
    int pid;
    int start;
    struct pinfo info;
    volatile int work;

    printf("\nTest 7: MLFQ Queue Demotion\n");

    pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        return;
    }

    if(pid == 0) {
        setnice(0);

        start = uptime();

        // Wait until the process moves from Q0 to Q1.
        while(uptime() - start < 50) {
            for(work = 0; work < 10000; work++)
                ;

            if(getpinfo(&info) < 0) {
                printf("FAIL: getpinfo\n");
                exit(1);
            }

            if(info.queue_level >= 1)
                break;
        }

        if(info.queue_level != 1) {
            printf("FAIL: Process did not reach Q1\n");
            exit(1);
        }

        printf("PASS: Process demoted to Q1\n");
        printf("CPU Ticks: %d\n", info.total_cpu_ticks);

        // Continue until the process moves to Q2.
        while(uptime() - start < 50) {
            for(work = 0; work < 10000; work++)
                ;

            if(getpinfo(&info) < 0) {
                printf("FAIL: getpinfo\n");
                exit(1);
            }

            if(info.queue_level == 2)
                break;
        }

        if(info.queue_level == 2) {
            printf("PASS: Process demoted to Q2\n");
            printf("CPU Ticks: %d\n", info.total_cpu_ticks);
        } else {
            printf("FAIL: Process did not reach Q2\n");
        }

        exit(0);
    }

    wait(0);
}
// Calculate effective priority using the MLFQ formula.
int
expected_effective_queue(int queue, int nice)
{
    int priority = queue + nice;

    if(priority < 0)
        priority = 0;

    if(priority > 2)
        priority = 2;

    return priority;
}


// Keep running until the process reaches Q2.
int
reach_q2(struct pinfo *info)
{
    int start = uptime();
    volatile int work;

    while(uptime() - start < 100) {
        for(work = 0; work < 10000; work++)
            ;

        if(getpinfo(info) < 0)
            return -1;

        if(info->queue_level == 2)
            return 0;
    }

    return -1;
}
// Test 8: Check periodic priority boost.
void
test_priority_boost(void)
{
    int pid;
    int wait_ticks;
    int nice_before;
    int total_before;
    struct pinfo info;

    printf("\nTest 8: Periodic Priority Boost\n");

    pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        return;
    }

    if(pid == 0) {
        setnice(1);

        if(reach_q2(&info) < 0) {
            printf("FAIL: Process did not reach Q2\n");
            exit(1);
        }

        nice_before = info.nice_value;
        total_before = info.total_cpu_ticks;

        printf("Process reached Q2\n");
        printf("Waiting for priority boost...\n");

        wait_ticks = 100 - (uptime() % 100);

        if(wait_ticks <= 0)
            wait_ticks = 100;

        pause(wait_ticks);

        if(getpinfo(&info) < 0) {
            printf("FAIL: getpinfo\n");
            exit(1);
        }

        if(info.queue_level == 0 &&
           info.nice_value == nice_before &&
           info.slice_ticks <= 1 &&
           info.total_cpu_ticks >= total_before) {

            printf("PASS: Process boosted to Q0\n");
            printf("PASS: Nice value preserved\n");
            printf("PASS: CPU ticks preserved\n");
        } else {
            printf("FAIL: Priority boost verification\n");
            printf("Queue: %d\n", info.queue_level);
            printf("Nice: %d\n", info.nice_value);
            printf("Slice: %d\n", info.slice_ticks);
        }

        exit(0);
    }

    wait(0);
}
// Test 9: Check effective priority calculation.
void
test_effective_priority(void)
{
    int pid;
    int effective;
    struct pinfo info;

    printf("\nTest 9: Effective Priority Calculation\n");

    pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        return;
    }

    if(pid == 0) {

        // Check negative nice value.
        setnice(-2);

        if(getpinfo(&info) < 0) {
            printf("FAIL: getpinfo\n");
            exit(1);
        }

        effective = expected_effective_queue(
            info.queue_level, info.nice_value);

        if(info.queue_level == 0 && effective == 0)
            printf("PASS: Negative nice gives effective Q0\n");
        else
            printf("FAIL: Negative nice calculation\n");


        // Check positive nice value.
        setnice(2);

        if(getpinfo(&info) < 0) {
            printf("FAIL: getpinfo\n");
            exit(1);
        }

        effective = expected_effective_queue(
            info.queue_level, info.nice_value);

        if(info.queue_level == 0 && effective == 2)
            printf("PASS: Positive nice gives effective Q2\n");
        else
            printf("FAIL: Positive nice calculation\n");

        exit(0);
    }

    wait(0);
}
// Test 10: Check child inheritance.
void
test_child_inheritance(void)
{
    int pid;
    int old_nice;
    struct pinfo parent_info;
    struct pinfo child_info;

    printf("\nTest 10: Child Process Inheritance\n");

    if(getpinfo(&parent_info) < 0) {
        printf("FAIL: getpinfo\n");
        return;
    }

    old_nice = parent_info.nice_value;

    setnice(1);

    pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        setnice(old_nice);
        return;
    }

    if(pid == 0) {

        if(getpinfo(&child_info) < 0) {
            printf("FAIL: getpinfo\n");
            exit(1);
        }

        if(child_info.queue_level == 0 &&
           child_info.nice_value == 1) {

            printf("PASS: Child starts in Q0\n");
            printf("PASS: Child inherits nice value\n");

        } else {
            printf("FAIL: Child inheritance\n");
            printf("Child Queue: %d\n", child_info.queue_level);
            printf("Child Nice: %d\n", child_info.nice_value);
        }

        printf("Child CPU Ticks: %d\n",
               child_info.total_cpu_ticks);

        exit(0);
    }

    wait(0);

    // Restore parent's original nice value.
    setnice(old_nice);
}
// Test 11: Check slice preservation during sleep.
void
test_sleep_slice(void)
{
    int pid;
    int start;
    struct pinfo before;
    struct pinfo after;
    volatile int work;

    printf("\nTest 11: Slice Preservation During Sleep\n");

    pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        return;
    }

    if(pid == 0) {

        if(reach_q2(&before) < 0) {
            printf("FAIL: Could not reach Q2\n");
            exit(1);
        }

        start = uptime();

        // Wait until the Q2 slice is between 1 and 2.
        while(uptime() - start < 100) {

            if(getpinfo(&before) < 0) {
                printf("FAIL: getpinfo\n");
                exit(1);
            }

            if(before.queue_level == 2 &&
               before.slice_ticks >= 1 &&
               before.slice_ticks <= 2)
                break;

            for(work = 0; work < 10000; work++)
                ;
        }

        if(before.queue_level != 2 ||
           before.slice_ticks < 1 ||
           before.slice_ticks > 2) {
            printf("FAIL: Could not find suitable Q2 slice\n");
            exit(1);
        }

        printf("Slice before sleep: %d\n", before.slice_ticks);

        pause(3);

        if(getpinfo(&after) < 0) {
            printf("FAIL: getpinfo\n");
            exit(1);
        }

        printf("Slice after sleep: %d\n", after.slice_ticks);

        if(after.queue_level == 2 &&
           after.slice_ticks >= before.slice_ticks &&
           after.slice_ticks <= before.slice_ticks + 2) {

            printf("PASS: Slice preserved during sleep\n");

        } else {
            printf("FAIL: Slice preservation\n");
        }

        exit(0);
    }

    wait(0);
}
// Test 12: Check Q2 time slice reset.
void
test_q2_slice_reset(void)
{
    int pid;
    int start;
    int initial_ticks;
    struct pinfo info;
    volatile int work;

    printf("\nTest 12: Q2 Time Slice Reset\n");

    pid = fork();

    if(pid < 0) {
        printf("FAIL: fork\n");
        return;
    }

    if(pid == 0) {

        if(reach_q2(&info) < 0) {
            printf("FAIL: Could not reach Q2\n");
            exit(1);
        }

        initial_ticks = info.total_cpu_ticks;
        start = uptime();

        // Continue running until at least 10 more CPU ticks.
        while(uptime() - start < 100) {

            for(work = 0; work < 10000; work++)
                ;

            if(getpinfo(&info) < 0) {
                printf("FAIL: getpinfo\n");
                exit(1);
            }

            if(info.total_cpu_ticks >= initial_ticks + 10)
                break;
        }

        printf("Queue Level: %d\n", info.queue_level);
        printf("Total CPU Ticks: %d\n", info.total_cpu_ticks);
        printf("Current Slice Ticks: %d\n", info.slice_ticks);

        if(info.queue_level == 2 &&
           info.total_cpu_ticks >= initial_ticks + 10 &&
           info.slice_ticks >= 0 &&
           info.slice_ticks < 8) {

            printf("PASS: Q2 remains Q2\n");
            printf("PASS: Q2 slice resets after 8 ticks\n");

        } else {
            printf("FAIL: Q2 slice reset verification\n");
        }

        exit(0);
    }

    wait(0);
}
// Test 13: Round-robin fairness.
void
test_round_robin(void)
{
    int fd[2];
    int pid;
    int i;
    int start;
    int min_ticks;
    int max_ticks;
    struct pinfo results[3];
    volatile int work;

    printf("\nTest 13: Round-Robin Fairness\n");

    if(pipe(fd) < 0) {
        printf("FAIL: pipe creation\n");
        return;
    }

    for(i = 0; i < 3; i++) {
        pid = fork();

        if(pid < 0) {
            printf("FAIL: fork\n");
            close(fd[0]);
            close(fd[1]);
            return;
        }

        if(pid == 0) {
            close(fd[0]);

            setnice(0);

            start = uptime();

            // Keep the child CPU-bound for 40 global ticks.
            while(uptime() - start < 40) {
                for(work = 0; work < 10000; work++)
                    ;
            }

            if(getpinfo(&results[0]) < 0)
                exit(1);

            write(fd[1], &results[0], sizeof(results[0]));

            close(fd[1]);
            exit(0);
        }
    }

    close(fd[1]);

    // Collect the results from all three children.
    for(i = 0; i < 3; i++) {
        if(read(fd[0], &results[i], sizeof(results[i])) !=
           sizeof(results[i])) {
            printf("FAIL: Could not read child results\n");
            close(fd[0]);
            while(wait(0) != -1)
                ;
            return;
        }
    }

    close(fd[0]);

    for(i = 0; i < 3; i++)
        wait(0);

    min_ticks = results[0].total_cpu_ticks;
    max_ticks = results[0].total_cpu_ticks;

    for(i = 0; i < 3; i++) {
        printf("Child PID: %d | CPU Ticks: %d\n",
               results[i].pid,
               results[i].total_cpu_ticks);

        if(results[i].total_cpu_ticks < min_ticks)
            min_ticks = results[i].total_cpu_ticks;

        if(results[i].total_cpu_ticks > max_ticks)
            max_ticks = results[i].total_cpu_ticks;
    }

    printf("Difference between maximum and minimum: %d\n",
           max_ticks - min_ticks);

    if(min_ticks > 0 && max_ticks - min_ticks <= 6)
        printf("PASS: Round-robin fairness verified\n");
    else
        printf("FAIL: CPU distribution is uneven\n");
}

// Main function
int
main(void)
{
    printf("\n================================\n");
    printf("       MLFQ SCHEDULER TEST      \n");
    printf("================================\n");

    test_normal_nice();
    test_positive_nice();
    test_negative_nice();
    test_invalid_nice();
    test_process_scheduling();
    test_getpinfo();
    test_queue_demotion();
    test_priority_boost();
    test_effective_priority();
    test_child_inheritance();
    test_sleep_slice();
    test_q2_slice_reset();
    test_round_robin();

    printf("\n================================\n");
    printf("       TESTING COMPLETED        \n");
    printf("================================\n");

    exit(0);
}
