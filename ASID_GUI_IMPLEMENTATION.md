# ARCH-2: ASID-Based TLB Management and Live GUI

## ASID implementation

- Each process-table slot is assigned a distinct nonzero ASID (`slot + 1`).
- The kernel probes the WARL `satp.ASID` field at boot. ASID mode is enabled only when the hardware can represent all `NPROC` identifiers.
- If ASIDs are unavailable, xv6 safely falls back to ASID 0 and the original full-TLB-flush behavior.
- Each process slot receives a new generation whenever its address space is created or changed.
- Each hart remembers the last generation it used for each process slot. Before using a changed generation, that hart executes `sfence.vma zero, asid`.
- The trampoline preserves full flushes for ASID 0, but avoids global TLB flushes when switching between a nonzero user ASID and the kernel's ASID 0.
- `growproc`, lazy page allocation, and `exec` update the generation so stale translations are invalidated on every hart before that process runs again.

This is a local-TLB design: each hart performs its own ASID-scoped invalidation when it next schedules the affected process. No remote TLB shootdown is needed because each hart tracks its own last-seen generation.

## Live GUI

`tools/xv6_dashboard.py` is a Tkinter desktop dashboard. It connects to QEMU's xv6 UART over `127.0.0.1:5555`; it does not use a web API or an external backend.

Run from the project root:

```bash
python3 tools/xv6_dashboard.py
```

Click **Start QEMU**. The dashboard runs `make qemu-gui CPUS=1` and connects to the serial console.

Dashboard tabs:
- **Overview**: live system summary and received event count.
- **MLFQ**: dispatch, demotion, and priority-boost events emitted by the kernel.
- **Trace / Sysinfo / PS**: syscall trace lines, free memory, active process count, and process snapshots.
- **FPU**: captured SAVE/RESTORE register snapshots for `fputest`.
- **ASID / TLB**: hardware ASID capability, process ASID, generation, and ASID-scoped invalidation events.
- **Serial Console**: interactive xv6 shell.

Buttons run `mlfqtest`, `fputest`, `asidtest`, `trace 32 ls`, `sysinfo`, and `ps`.

The GUI displays only values received from xv6/QEMU. TLB hit/miss counters are intentionally not shown: generic RISC-V hardware does not guarantee such counters. The dashboard reports actual ASID and invalidation events instead.

## Build and test

```bash
make clean
make qemu CPUS=1
```

At the xv6 prompt, run:

```text
mlfqtest
fputest
asidtest
trace 32 ls
sysinfo
ps
```

For the GUI, exit the terminal QEMU instance and run the Python dashboard command above.

**Verification note:** the project archive was updated with source changes, but this environment does not have the RISC-V cross-compiler or QEMU installed. Build and runtime tests must be run in the user's WSL environment before treating the implementation as verified.
