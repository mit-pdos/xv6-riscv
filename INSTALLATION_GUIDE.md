# SchedX — Beginner-Friendly Installation & Execution Guide (`INSTALLATION_GUIDE.md`)

This step-by-step guide walks through setting up, building, running, and testing **SchedX** on **Windows 11 with WSL2 (Ubuntu 24.04)**.

---

## 1. Prerequisites on Windows 11

1. Open **PowerShell** (as Administrator if installing WSL for the first time) and ensure WSL2 Ubuntu 24.04 is installed:
   ```powershell
   wsl --list --verbose
   ```
   You should see `Ubuntu-24.04` with `VERSION 2`. If not installed yet, run:
   ```powershell
   wsl --install -d Ubuntu-24.04
   ```
2. Open the **Ubuntu 24.04** terminal from the Windows Start Menu (or run `wsl -d Ubuntu-24.04` in Windows Terminal).

---

## 2. Installing & Verifying Dependencies (Inside Ubuntu)

Run the following commands inside your **Ubuntu 24.04** terminal:

```bash
sudo apt update
sudo apt install -y git build-essential gdb-multiarch qemu-system-misc \
  gcc-riscv64-linux-gnu binutils-riscv64-linux-gnu gcc-riscv64-unknown-elf \
  perl bc python3
```

Verify that the RISC-V compiler and QEMU (`>= 7.2`, required by `Makefile`) are installed:

```bash
riscv64-unknown-elf-gcc --version
qemu-system-riscv64 --version
python3 --version
```

> **Note:** `Makefile` automatically checks `MIN_QEMU_VERSION = 7.2` and auto-detects `riscv64-unknown-elf-` or `riscv64-linux-gnu-`.

---

## 3. Navigating to the SchedX Repository

Inside Ubuntu, move to the actual project folder:

```bash
cd /home/huzaifa/projects/SchedX-xv6-riscv
ls
```

You should see `kernel/`, `user/`, `mkfs/`, `Makefile`, `README.md`, and the SchedX documentation files.

---

## 4. Opening the Repository in Antigravity or VS Code

- **In Antigravity / VS Code (from Windows):** Open folder using the WSL UNC path:
  ```text
  \\wsl.localhost\Ubuntu-24.04\home\huzaifa\projects\SchedX-xv6-riscv
  ```
- **Or from inside the Ubuntu terminal (VS Code Remote - WSL):**
  ```bash
  cd /home/huzaifa/projects/SchedX-xv6-riscv
  code .
  ```

---

## 5. Building the Kernel and Disk Image

Run a clean build from `/home/huzaifa/projects/SchedX-xv6-riscv`:

```bash
make clean
make kernel/kernel fs.img
```

What this builds:
- `kernel/kernel` — The compiled 64-bit RISC-V xv6 + SchedX OS kernel (compiled with `-Wall -Werror`).
- `user/_*` — All 20 stock xv6 programs plus all 10 SchedX user programs (`_schedctl`, `_ps`, `_schedbench`, `_priotest`, `_agingtest`, `_mlfqtest`, `_rrtest`, `_fcfstest`, `_cpulimittest`, `_memlimittest`).
- `fs.img` — The 2000-block filesystem disk image (`~1469` blocks used).

---

## 6. Starting and Exiting QEMU Safely

### Boot on 1 CPU (Recommended for Deterministic Policy Demos)
```bash
make CPUS=1 qemu
```
Use `CPUS=1` when demonstrating **FCFS**, **Priority**, **Aging**, **MLFQ**, **RR quantum scaling**, or **`schedbench`**, so single-core scheduling order is clearly visible without 3 CPUs running jobs in parallel.

### Boot on 3 CPUs (Default SMP Multiprocessor Mode)
```bash
make qemu
```
You will see:
```text
xv6 kernel is booting

hart 1 starting
hart 2 starting
init: starting sh
$
```

### How to Exit QEMU Safely
1. Press **`Ctrl + A`** together, then **release both keys**.
2. Press **`X`**.

QEMU will immediately stop and return you to the Ubuntu bash prompt. *(Never close the terminal window abruptly while running disk tests if you want to keep logs clean.)*

---

## 7. Rebuilding After Code Changes

Whenever you edit any `.c` or `.h` file in `kernel/` or `user/`:

```bash
make kernel/kernel fs.img
```

If you changed a shared header (`kernel/schedx.h` or `kernel/proc.h`) or want a guaranteed fresh build:

```bash
make clean && make kernel/kernel fs.img
```

---

## 8. Running Every SchedX Command Inside xv6

Once you see the `$ ` prompt inside QEMU, you can run any of these real commands:

```sh
# 1. Inspect current scheduler status and CPU utilization
schedctl status

# 2. Switch scheduling policies at runtime
schedctl prio 5
schedctl mlfq 40
schedctl rr 4
schedctl fcfs
schedctl baseline

# 3. View live process performance table & run controlled analyzer check
ps
ps test

# 4. Run individual module verification suites
priotest
agingtest
mlfqtest
rrtest
fcfstest
schedctl test
cpulimittest
memlimittest

# 5. Run the multi-policy benchmark comparison
schedbench mixed
schedbench
```

### Running the Automated Stock xv6 Baseline Regression Suite (From Ubuntu Bash)
```bash
python3 ./test-xv6.py -q usertests
```
Expected final line: `ALL TESTS PASSED`.
