# SchedX — Complete Viva Preparation Guide (`VIVA_QUESTIONS.md`)

10 tailored viva questions with clear, beginner-friendly answers for each of the 5 students (50 questions total), verified against the actual SchedX implementation.

---

## 1. Huzaifa — Priority-Based CPU Scheduling (M01) & Dynamic Priority Aging (M02)

1. **Q: What is the priority range in SchedX, and does a smaller or larger number mean higher priority?**  
   **A:** The range is `PRIO_MIN = 0` (highest priority) to `PRIO_MAX = 31` (lowest priority), with default `PRIO_DEFAULT = 15`. Just like Unix `nice`, a smaller number means higher priority.
2. **Q: How does `pick_priority()` choose the next process without causing a spinlock deadlock?**  
   **A:** It uses a single-lock scan + lock-verify approach: it locks and unlocks each `proc[idx]` one at a time to find the `RUNNABLE` process with the lowest `eff_prio`, then locks the winner and re-checks `state == RUNNABLE` (retrying up to 3 times if another CPU took it). It never holds two `p->lock`s at once.
3. **Q: How are ties broken when two runnable processes have the exact same priority?**  
   **A:** `pick_priority()` starts scanning circularly from `(c->rr_cursor + 1) % NPROC` and uses strict `<` (`p->eff_prio < best_prio`). Combined with slice preemption (`slice_ticks >= rr_quantum`), equal-priority processes rotate fairly in Round-Robin order.
4. **Q: What happens when a high-priority process wakes up while a low-priority process is running?**  
   **A:** On the next timer tick, `schedx_should_preempt()` calls `has_higher_prio_runnable(cur_prio)`, sees a `RUNNABLE` process with `eff_prio < cur_prio`, and returns `1` so the low-priority process yields immediately.
5. **Q: What priority does a newly forked child get?**  
   **A:** In `kfork()`, we snapshot the parent's `base_prio` before allocating the child and pass it to `schedx_proc_fork_inherit()`, so the child inherits its parent's `base_prio` (with `eff_prio = base_prio`) without nesting two `p->lock`s.
6. **Q: Why do we store both `base_prio` and `eff_prio` in `struct proc`?**  
   **A:** `base_prio` remembers the process's permanent static priority, while `eff_prio` is temporarily lowered (boosted) by Dynamic Priority Aging while the process waits. Once dispatched in `schedx_pick_next()`, `eff_prio` resets to `base_prio` so the boost is temporary.
7. **Q: How does Dynamic Priority Aging prevent starvation without causing uncontrolled boosts?**  
   **A:** Each tick a `RUNNABLE` process waits, `wait_since_run` increments (with an overflow guard `< 0xffffffffU`). When `wait_since_run >= aging_interval`, it resets to `0` and decrements `eff_prio` by `1`, clamped at `PRIO_MIN = 0`. Resetting `wait_since_run` spaces boosts evenly.
8. **Q: How did you prevent sleeping processes (like `pause()`) from being falsely aged?**  
   **A:** In `kernel/trap.c:clockintr()`, we call `schedx_tick()` **before** `wakeup(&ticks)`. That way, processes sleeping in `pause()` are still in `SLEEPING` state during tick accounting, so they get `stime++` and zero aging boosts.
9. **Q: Does Dynamic Priority Aging interfere with MLFQ or FCFS?**  
   **A:** No. In `schedx_tick()`, `do_aging` is strictly gated by `policy == SCHED_PRIORITY && aging_enabled && aging_int > 0`. Under MLFQ, RR, or FCFS, aging does not run at all.
10. **Q: What happens if a user passes an invalid priority like `-5` or `40` to `setpriority()`?**  
    **A:** `schedx_set_priority()` checks `prio < PRIO_MIN || prio > PRIO_MAX || pid < 0` and immediately returns `-1` without modifying any process state.

---

## 2. Haseeb — Multilevel Feedback Queue (M03) & Configurable Round Robin (M04)

1. **Q: Why do we need MLFQ when we already have Priority Scheduling?**  
   **A:** Priority scheduling requires users to know and set priorities manually. MLFQ automatically learns process behavior: interactive jobs stay in high queues (`Q0`/`Q1`) with fast response, while CPU hogs automatically demote to `Q3`.
2. **Q: How many MLFQ queues exist and what are their time quanta?**  
   **A:** There are 4 queues (`MLFQ_LEVELS = 4`): `Q0` (highest, quantum `1` tick), `Q1` (`2` ticks), `Q2` (`4` ticks), and `Q3` (lowest, `8` ticks).
3. **Q: Which queue does a new process start in, and how does `pick_mlfq()` select a process?**  
   **A:** Every new process starts in `Q0` (`mlfq_level = 0`). `pick_mlfq()` selects the `RUNNABLE` process with the smallest `mlfq_level`, breaking ties within the same queue by smallest `mlfq_seq` (FIFO/RR order).
4. **Q: How does MLFQ prevent a process from "gaming" `Q0` by sleeping right before its quantum expires?**  
   **A:** We track cumulative CPU ticks spent at the current level in `p->mlfq_level_ticks`. When a process calls `sleep()`, `schedx_on_sleep()` resets `slice_ticks = 0` but **preserves** `mlfq_level_ticks`, so cumulative usage still triggers demotion.
5. **Q: How does MLFQ prevent starvation of processes stuck in `Q3`?**  
   **A:** Every `mlfq_boost_ticks` (default `50`, configurable `10..1000` via `setsched(SCHED_MLFQ, boost)`), hart 0's `schedx_tick()` promotes all active processes back to `Q0` (`mlfq_level = 0`).
6. **Q: What bug did you solve for a process that is `RUNNING` on the exact MLFQ boost tick?**  
   **A:** On the boost tick, `schedx_tick()` runs inside `clockintr()` right before `usertrap()` calls `schedx_on_timer_tick(p)`. If we set `mlfq_level_ticks = 0`, the pre-boost tick would immediately increment it to `1` and re-demote `p` from `Q0 -> Q1`. Setting `mlfq_level_ticks = -1` for `RUNNING` processes fixes this so it becomes `0` cleanly.
7. **Q: What happens if a `Q0` interactive process wakes up while a `Q3` CPU hog is mid-slice?**  
   **A:** At the next timer tick, `schedx_should_preempt()` calls `has_higher_mlfq_runnable(cur_level)` and preempts the `Q3` hog immediately so the `Q0` job runs without waiting 7 more ticks.
8. **Q: In Configurable Round Robin, did you change the hardware timer frequency?**  
   **A:** No. Keeping `w_stimecmp(r_time() + 1000000)` unchanged preserves `ticks`, `uptime()`, and `pause(n)` compatibility. Instead, we count `p->slice_ticks` per timer interrupt and yield only when `slice_ticks >= rr_quantum`.
9. **Q: What are the safe bounds for `rr_quantum`, and what happens on invalid input?**  
   **A:** `RR_QUANTUM_MIN = 1` to `RR_QUANTUM_MAX = 100` (default `1` = stock xv6). Passing negative values or `> 100` returns `-1` and leaves the existing quantum untouched.
10. **Q: How do you ensure Round Robin rotates fairly instead of always picking low `proc[]` indices?**  
    **A:** Each CPU maintains `c->rr_cursor` and `pick_rr()` scans circularly starting at `(c->rr_cursor + 1) % NPROC`. Our `rrtest` proved switches scale cleanly (`29 -> 6 -> 3` for `Q=1, 5, 15`) with equal `rtime`.

---

## 3. Ibraheem — First Come First Served (M05) & Runtime Policy Selection (M06)

1. **Q: How is your FCFS genuinely non-preemptive instead of disguised Round Robin?**  
   **A:** Under `SCHED_FCFS`, `schedx_should_preempt()` returns `0` on timer interrupts (unless `p->killed` is set). Thus a running process is never timer-preempted and runs until it voluntarily sleeps, exits, or is killed—verified by `sw=1` for every pure CPU job in `fcfstest` on `CPUS=1`.
2. **Q: If FCFS is non-preemptive, why didn't you disable hardware timer interrupts?**  
   **A:** Disabling timer interrupts would freeze `ticks`, break `pause()`, stop `schedx_tick()` accounting, and prevent `kill()` or CPU Time Limits from stopping infinite loops. Keeping timer interrupts on while skipping `yield()` keeps the kernel safe and responsive.
3. **Q: How does FCFS break ties when two processes are created in the exact same timer tick?**  
   **A:** Every process gets a strictly increasing 64-bit `p->seq` from `__atomic_fetch_add(&next_seq, 1, __ATOMIC_RELAXED)`, so no two processes ever have the same `seq`.
4. **Q: What happens to a process's FCFS order when it sleeps for I/O and wakes up later?**  
   **A:** In `schedx_on_wakeup()`, we assign a fresh tail `p->seq = schedx_alloc_seq()`, so a woken process joins the back of the ready queue instead of jumping ahead of processes already waiting.
5. **Q: Why does FCFS show overlapping execution on `CPUS=3`?**  
   **A:** On a 3-core SMP system, 3 harts call `scheduler()` in parallel, so the 3 oldest runnable processes run simultaneously on the 3 cores (each non-preemptively). Strict serial FCFS applies on `CPUS=1`.
6. **Q: How does `schedx_set_policy()` prevent another CPU from seeing half-updated policy settings?**  
   **A:** Under `schedx_lock`, it writes all policy parameters (`rr_quantum`, `aging_interval`, `mlfq_boost_ticks`) **first**, and publishes `schedx_cfg.policy` **last** using `__ATOMIC_RELEASE`. Readers load `policy` with `__ATOMIC_ACQUIRE`, guaranteeing a consistent view.
7. **Q: What happens to historical metrics (`rtime`, `wtime`, `ctx_switches`) when switching policies at runtime?**  
   **A:** They are **never reset**. Only transient scheduling fields (`slice_ticks`, `wait_since_run`, `eff_prio`, and MLFQ queue fields when entering MLFQ) are normalized.
8. **Q: What lock-ordering rule protects the unified scheduler from deadlocks?**  
   **A:** Strict order: `wait_lock -> p->lock`. `tickslock` and `schedx_lock` are never held while acquiring `p->lock` or calling `swtch()`, and at most one `p->lock` is held at a time.
9. **Q: What policy does SchedX boot into by default and why?**  
   **A:** `SCHED_RR` with `rr_quantum = 1` (identical to stock xv6), ensuring zero regression on existing xv6 behavior and `usertests`.
10. **Q: How can a user inspect or switch policies from the xv6 shell?**  
    **A:** Using `schedctl status`, `schedctl baseline`, `schedctl rr <q>`, `schedctl fcfs`, `schedctl prio <interval|off>`, `schedctl mlfq <boost>`, and `schedctl test`.

---

## 4. Sajid — Process Performance Analyzer (M07) & Benchmark & Comparison Tool (M08)

1. **Q: How are Waiting Time, Turnaround Time, Response Time, and CPU Time defined in SchedX?**  
   **A:** `CPU Time = rtime` (ticks in `RUNNING`), `Waiting Time = wtime` (ticks in `RUNNABLE`), `Response Time = first_run_tick - ctime`, and `Turnaround Time = etime - ctime`.
2. **Q: Why is `schedx_tick()` called only on hart 0 (`if (cpuid() == 0)`)?**  
   **A:** Every hart receives timer interrupts, but only hart 0 increments global `ticks`. Running `schedx_tick()` only on hart 0 prevents SMP double- or triple-counting of `rtime`, `wtime`, and `stime`.
3. **Q: Why can't we just read metrics after `wait()` returns? Why did you add `waitx()`?**  
   **A:** Stock `kwait()` calls `freeproc(pp)`, which wipes `struct proc` before returning to user space. `kwaitx()` copies `struct proc_metrics` to user space **before** calling `freeproc(pp)`.
4. **Q: Why does `schedx_get_procinfo()` release `p->lock` and `wait_lock` before calling `copyout()`?**  
   **A:** In modern xv6, `copyout()` can trigger `vmfault()` -> `kalloc()` (which acquires `kmem.lock`). Copying into a temporary kernel struct and releasing locks before `copyout()` avoids holding process locks during memory allocation.
5. **Q: Why is `ptable[NPROC]` declared `static` in `user/ps.c` instead of a local variable inside `main()`?**  
   **A:** xv6 gives each user process only 1 stack page (`USERSTACK = 1`, 4096 bytes). `struct proc_info[64]` is ~6 KB and would immediately overflow the stack if placed locally.
6. **Q: How did you calculate CPU utilization accurately when `NCPU = 8` but QEMU runs with `CPUS=1` or `CPUS=3`?**  
   **A:** Each booted hart calls `schedx_cpu_online(cpuid())` in `main()`. `schedx_tick()` only counts `busy_ticks`/`idle_ticks` for online CPUs, so offline harts never dilute `Total CPU Util`.
7. **Q: How do you print percentages like `56.1%` when xv6's `printf` does not support `%f`?**  
   **A:** Using integer fixed-point arithmetic: `util_x10 = (busy * 1000) / total`, printed as `%d.%d%%` (`util_x10 / 10`, `util_x10 % 10`).
8. **Q: How does `schedbench` separate harness overhead from measured worker performance?**  
   **A:** `AvgCPU`, `AvgWait`, `AvgTurn`, `AvgResp`, and `WorkerSW` are summed strictly from the reaped worker children via `waitx()`, excluding the `schedbench` parent's own stats.
9. **Q: Which policy won in `schedbench`, and is one policy universally best?**  
   **A:** No single policy is universally best: **FCFS** had the fewest switches (`4`) on CPU-bound jobs but the worst response (`11.2`) and utilization (`75%`) on Mixed due to the convoy effect; **PRIO+Age** had the best turnaround (`10.2–11.5`) when priorities were known; **MLFQ** achieved the best automatic response (`1.2–1.5`) and `100%` utilization on Mixed without manual hints.
10. **Q: What metrics are approximate or unsupported in SchedX?**  
    **A:** All tick metrics have ~0.1s discrete quantization (±1 tick boundary), and sub-tick cycle latency or voluntary vs. involuntary context-switch splits are not tracked.

---

## 5. Abu Bakar — CPU Time Limit Manager (M09) & Process Memory Limit Manager (M10)

1. **Q: How is a CPU time limit enforced without corrupting locks or the scheduler?**  
   **A:** In `schedx_tick()`, when `p->state == RUNNING` and `p->rtime >= p->cpu_limit`, we only set `p->limit_killed = LIMIT_CPU` and `p->killed = 1` under `p->lock`—we never call `kexit()` inside an interrupt. `usertrap()` safely executes `kexit(-1)` in process context before returning to user space.
2. **Q: Does a CPU time limit still stop an infinite loop under non-preemptive FCFS?**  
   **A:** Yes! Even under FCFS, hardware timer interrupts still fire into `usertrap()`, which checks `if (killed(p)) kexit(-1);` before `schedx_should_preempt()`. Verified in `cpulimittest`: `[FCFS] limit=6 -> exit=-1 rtime=6 limit_killed=1`.
3. **Q: Does sleeping in `pause()` consume a process's CPU time limit?**  
   **A:** No. While `SLEEPING`, `schedx_tick()` increments `p->stime`, not `p->rtime`. Verified in `cpulimittest` where a `limit=5` sleeper slept `12` ticks and exited normally (`exit=0`).
4. **Q: What happens if someone tries to set a CPU or memory limit on `init` (PID 1)?**  
   **A:** Both `schedx_set_cpu_limit()` and `schedx_set_mem_limit()` explicitly reject `p == initproc` and return `-1` to protect system stability.
5. **Q: Do forked children inherit CPU and memory limits?**  
   **A:** Yes, via `schedx_proc_fork_inherit()`. For CPU limits, the child inherits `cpu_limit` with a fresh `rtime = 0`. For memory limits, `kfork()` also checks `p->sz <= parent_mem_limit` before `uvmcopy()`. On process exit, `freeproc()` resets both limits to `0`.
6. **Q: What exact quantity does `mem_limit` measure?**  
   **A:** It caps per-process **user virtual address-space size `p->sz`** in bytes (text, data/bss, stack + guard page, and heap). `mem_limit == 0` means unlimited.
7. **Q: Why wasn't checking `mem_limit` only inside `growproc()` enough in this xv6 repository?**  
   **A:** Modern xv6 has `sys_sbrk(n, SBRK_LAZY)` (`sbrklazy()`), which bypasses `growproc()` and increments `p->sz` directly! We enforce `schedx_check_mem_limit()` across **all 5 paths**: `growproc()`, `sys_sbrk()` (lazy branch), `vmfault()`, `kexec()`, and `kfork()`.
8. **Q: Why did you make `schedx_check_mem_limit()` lock-free using `__atomic_load_n`?**  
   **A:** Because `vmfault()` can be called from `copyout()` inside `kwait()` while `wait_lock` and child `pp->lock` are already held. Acquiring `myproc()->lock` inside `vmfault()` would nest two `p->lock`s and risk deadlock; atomic load/store makes it 100% deadlock-free.
9. **Q: What happens if a process sets a memory limit smaller than its current `p->sz`, or shrinks memory with `sbrk(-n)`?**  
   **A:** Setting `max_bytes > 0 && max_bytes < p->sz` is rejected (`-1`). Shrinking with `sbrk(-n)` calls `uvmdealloc()` and lowers `p->sz`, immediately reclaiming headroom under `mem_limit`.
10. **Q: What happens when `exec()` tries to load a program larger than `p->mem_limit`?**  
    **A:** `kexec()` checks `schedx_check_mem_limit(p, sz)` before committing the new page table. If exceeded, it jumps to `bad:`, frees the temporary page table, returns `-1`, and leaves the calling process intact.
