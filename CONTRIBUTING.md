# SchedX — Contributing & Kernel Engineering Guidelines (`CONTRIBUTING.md`)

> **Status:** Design Specification (Pre-Implementation — Awaiting Approval)

---

## 1. Branching & Pull Request Workflow

- **Protected `main` branch:** `main` must always build cleanly and pass `./test-xv6.py -q usertests`.
- **Feature branches:** Name branches `feat/<module>-<short-desc>` (e.g., `feat/m06-policy-switch`, `feat/m03-mlfq`, `feat/m10-memlimit`).
- **Phase 0 First:** Do not branch feature work until the shared contract (`kernel/schedx.h`, `kernel/syscall.h` IDs `23..30`, and `struct proc`/`struct cpu` fields) is merged into `main`.
- **PR Checklist:**
  1. `make clean && make kernel/kernel fs.img` succeeds with zero warnings (`-Wall -Werror`).
  2. `./test-xv6.py -q usertests` passes.
  3. Module-specific test cases from `TESTING_PLAN.md` pass on `CPUS=1` and `CPUS=3`.
  4. `make fmt` (`clang-format`) has been run on modified C/H files.

---

## 2. xv6-RISC-V Kernel Coding Rules (Mandatory)

1. **Respect the Modern xv6 API in This Repo:**
   - Use `printk()` in kernel code (not `printf()`).
   - Use `sleep_prepare(chan)` + `sleep()` (not legacy `sleep(chan, lk)`).
   - Use `pause(n)` in userland (not `sleep(n)`).
   - Remember `copyin()`/`copyout()`/`copyinstr()` take `p->sz` as their second argument.
2. **Spinlock Discipline:**
   - Never hold `tickslock` while calling `schedx_tick()` or acquiring `p->lock`.
   - Never hold `schedx_lock` while calling `swtch()` or acquiring `p->lock`.
   - Never hold two `p->lock`s simultaneously.
   - Never call `copyin()`, `copyout()`, `kalloc()`, `kexit()`, or `sleep()` while holding a spinlock (note: `copyout()` can invoke `vmfault()` -> `kalloc()`).
3. **Never Reset Historical Metrics on Policy Switch:**
   - `ctime`, `first_run_tick`, `etime`, `rtime`, `wtime`, `stime`, `ctx_switches`, and CPU `busy_ticks`/`idle_ticks` are append-only historical counters.
4. **User-Space Constraints:**
   - `USERSTACK = 1` (4096 bytes). Never allocate large arrays (e.g., `struct proc_info[64]`) on the stack in user programs; use `static` or `malloc()`.
   - No `%f` in `user/printf.c`; use integer fixed-point math for percentages and averages.
   - Watch `fs.img` size (`FSSIZE = 2000` in `kernel/param.h`) when adding new `UPROGS` binaries.
5. **Preserve Existing xv6 Behavior:**
   - Boot defaults MUST remain `SCHED_RR`, `rr_quantum = 1`, `cpu_limit = 0`, `mem_limit = 0`.
   - Never break existing syscalls `1..22` or modify `init` / `sh` in ways that break `usertests`.
