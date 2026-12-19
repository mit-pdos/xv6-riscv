# SchedX — Advanced Process Scheduling & Resource Management System for xv6-RISC-V

**SchedX** is a university Operating Systems project built on top of MIT's **xv6-RISC-V** teaching operating system. It upgrades xv6's basic fixed 1-tick Round-Robin scheduler into a unified, runtime-switchable scheduling and resource-management subsystem with real kernel-level performance accounting, benchmarking, CPU time caps, and memory caps.

---

## 1. What Is SchedX? (Simple Introduction)

- **What is xv6?** xv6 is a small, clean Unix-like operating system created by MIT for teaching how real OS kernels work on 64-bit RISC-V processors.
- **What is a process?** A running program with its own memory space, CPU registers, open files, and kernel state (`RUNNING`, `RUNNABLE`, `SLEEPING`, `ZOMBIE`).
- **What is CPU scheduling?** When multiple programs want the CPU at the same time, the OS scheduler decides **which process runs next** and **for how long**.
- **Why did we upgrade xv6?** Stock xv6 only uses one hardcoded policy: scan the process table in array order and switch every single timer tick (~0.1s). It has no priorities, no starvation protection, no feedback queues, no configurable quantum, no performance metrics, and no CPU or memory limits.
- **What makes SchedX a genuine OS project?** Every scheduling policy, timer-tick counter, aging boost, MLFQ demotion, CPU limit kill, and memory limit check executes inside the **real RISC-V kernel** (`kernel/schedx.c`, `kernel/proc.c`, `kernel/trap.c`, `kernel/vm.c`, `kernel/exec.c`, `kernel/sysproc.c`), not as a user-space simulation.

---

## 2. Original xv6 vs. SchedX

| Feature | Original xv6-RISC-V | SchedX (Upgraded xv6-RISC-V) | How SchedX Improves the System |
| :--- | :--- | :--- | :--- |
| **Scheduling Policy** | Fixed 1-tick Round Robin only | 4 runtime-switchable policies: **RR**, **FCFS**, **Priority**, **MLFQ** | Adapts to batch, interactive, priority, or mixed workloads without rebooting |
| **Time Quantum** | Hardcoded to 1 tick | Configurable **1–100 ticks** (`SCHED_RR`) | Tunes context-switch overhead vs. responsiveness |
| **Process Priority** | None (all processes equal) | Static + dynamic priority (`0` highest .. `31` lowest) + fork inheritance | Important/interactive tasks finish faster |
| **Starvation Prevention** | None | **Dynamic Priority Aging** (`SCHED_PRIORITY`) & **Periodic Boost** (`SCHED_MLFQ`) | Low-priority jobs always make progress |
| **Interactive vs. CPU Hog** | Treated identically | **4-Level MLFQ** (`Q0..Q3`, quanta `1,2,4,8`) with anti-gaming | Interactive jobs stay responsive without manual priority hints |
| **Process Metrics** | Only global `uptime()` ticks | Per-process `rtime`, `wtime`, `stime`, response, turnaround, runs & per-CPU utilization | Full visibility into real kernel scheduling behavior (`ps`, `waitx`) |
| **Benchmarking** | None | Built-in **`schedbench`** comparing all 5 policy modes | Reproducible quantitative comparison across CPU, I/O, and mixed workloads |
| **CPU Resource Limits** | Unlimited (infinite loop runs forever) | Per-process **`setcpulimit`** (enforced even under non-preemptive FCFS) | Stops runaway processes safely in kernel space |
| **Memory Resource Limits** | Limited only by 128 MB RAM | Per-process **`setmemlimit`** across `sbrk`, `sbrklazy`, `vmfault`, `exec`, `fork` | Prevents one process from exhausting system memory |
| **Baseline Compatibility** | Stock xv6 | Boots into `SCHED_RR (Q=1)` with limits `0` (unlimited) | Passes 100% of stock `./test-xv6.py -q usertests` |

---

## 3. Team & Module Allocation (5 BSCS Students)

| Student | Assigned Modules | Primary Commands to Demo |
| :--- | :--- | :--- |
| **Huzaifa** | **M01** Priority-Based CPU Scheduling, **M02** Dynamic Priority Aging | `priotest`, `agingtest`, `schedctl prio` |
| **Haseeb** | **M03** Multilevel Feedback Queue (MLFQ), **M04** Configurable Round Robin | `mlfqtest`, `rrtest`, `schedctl mlfq`, `schedctl rr` |
| **Ibraheem** | **M05** First Come First Served (FCFS), **M06** Runtime Policy Selection | `fcfstest`, `schedctl`, `schedctl test` |
| **Sajid** | **M07** Process Performance Analyzer, **M08** Benchmark & Comparison Tool | `ps`, `ps test`, `schedbench` |
| **Abu Bakar** | **M09** CPU Time Limit Manager, **M10** Process Memory Limit Manager | `cpulimittest`, `memlimittest` |

---

## 4. Quick Start (WSL2 Ubuntu)

```bash
cd /home/huzaifa/projects/SchedX-xv6-riscv
make clean
make kernel/kernel fs.img

# Boot QEMU on 1 CPU (best for deterministic scheduling demos)
make CPUS=1 qemu

# Or boot QEMU on 3 CPUs (default SMP mode)
make qemu
```

To exit QEMU safely at any time: press **`Ctrl + A`**, release both keys, then press **`X`**.

---

## 5. Documentation Map

- [PROJECT_REPORT.md](PROJECT_REPORT.md) — Complete university project report & teacher presentation script.
- [MODULE_ASSIGNMENT.md](MODULE_ASSIGNMENT.md) — Detailed 5-student responsibilities, file ownership, and dependency graph.
- [INSTALLATION_GUIDE.md](INSTALLATION_GUIDE.md) — Step-by-step Windows 11 + WSL2 Ubuntu setup, build, and QEMU guide.
- [COMMAND_REFERENCE.md](COMMAND_REFERENCE.md) — Complete reference for every SchedX shell command.
- [DEMONSTRATION_GUIDE.md](DEMONSTRATION_GUIDE.md) — Live 5-student demo script with actual commands and outputs.
- [VIVA_QUESTIONS.md](VIVA_QUESTIONS.md) — 50+ student-specific viva questions and clear answers (10+ per student).
- [TEST_RESULTS.md](TEST_RESULTS.md) — Verified build, boot, baseline `usertests`, and SchedX test outcomes.
- Technical specs: [PROJECT_SPEC.md](PROJECT_SPEC.md), [KERNEL_ARCHITECTURE.md](KERNEL_ARCHITECTURE.md), [SYSCALL_DESIGN.md](SYSCALL_DESIGN.md), [TESTING_PLAN.md](TESTING_PLAN.md), [CONTRIBUTING.md](CONTRIBUTING.md).
