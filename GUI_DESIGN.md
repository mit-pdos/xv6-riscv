# Unified xv6 GUI Design

The implemented dashboard is `tools/xv6_dashboard.py` (Tkinter). It connects directly to the QEMU UART over a local TCP serial endpoint. Kernel telemetry is emitted in structured `[MLFQ]`, `[FPU ...]`, and `[ASID]` lines; existing trace, sysinfo, and `ps` output is parsed from the same serial stream.

The dashboard covers all four selected project modules:
1. OS-1 MLFQ scheduler + nice.
2. OS-5 trace + sysinfo + ps.
3. ARCH-1 FPU context switching.
4. ARCH-2 ASID-based TLB management.

Start it with `python3 tools/xv6_dashboard.py`, then click Start QEMU. It runs `make qemu-gui CPUS=1`.
