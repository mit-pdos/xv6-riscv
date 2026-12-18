#!/usr/bin/env python3
"""
xv6 Live Dashboard
A small Tkinter front end for the xv6 UART exposed by `make qemu-gui`.
No web service, API, or third-party Python package is required.
"""
import os
import re
import socket
import subprocess
import threading
import time
import queue
import tkinter as tk
from tkinter import ttk, messagebox

HOST = "127.0.0.1"
PORT = 5555
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)) )


class XV6Dashboard:
    def __init__(self, root):
        self.root = root
        self.root.title("xv6-riscv | Live Architecture & OS Dashboard")
        self.root.geometry("1120x760")
        self.root.minsize(900, 600)
        self._configure_style()
        self.events = queue.Queue()
        self.proc = None
        self.sock = None
        self.reader = None
        self.running = False
        self.sysinfo = {"memory": "—", "processes": "—"}
        self._build_ui()
        self.root.after(100, self._drain_events)
        self.root.protocol("WM_DELETE_WINDOW", self.close)

    def _configure_style(self):
        style = ttk.Style()
        style.theme_use("clam")

        self.root.configure(bg="#eef2f7")

        style.configure(
            "TFrame",
            background="#eef2f7"
        )

        style.configure(
            "TLabel",
            background="#eef2f7",
            foreground="#243247",
            font=("Segoe UI", 10)
        )

        style.configure(
            "TLabelframe",
            background="#ffffff",
            bordercolor="#d5deea",
            relief="solid"
        )

        style.configure(
            "TLabelframe.Label",
            background="#eef2f7",
            foreground="#17365d",
            font=("Segoe UI", 10, "bold")
        )

        style.configure(
            "TButton",
            font=("Segoe UI", 9, "bold"),
            padding=(10, 7),
            background="#1d4ed8",
            foreground="#ffffff"
        )

        style.map(
            "TButton",
            background=[("active", "#1e40af"), ("pressed", "#1e3a8a")]
        )

        style.configure(
            "Treeview",
            background="#ffffff",
            foreground="#243247",
            fieldbackground="#ffffff",
            rowheight=29,
            font=("Segoe UI", 9)
        )

        style.configure(
            "Treeview.Heading",
            background="#dbeafe",
            foreground="#17365d",
            font=("Segoe UI", 9, "bold"),
            padding=8
        )

        style.map(
            "Treeview",
            background=[("selected", "#bfdbfe")],
            foreground=[("selected", "#172554")]
        )

        style.configure(
            "TNotebook",
            background="#eef2f7",
            borderwidth=0
        )

        style.configure(
            "TNotebook.Tab",
            padding=(15, 9),
            font=("Segoe UI", 9, "bold")
        )
    def _build_ui(self):
        top = ttk.Frame(self.root, padding=10)
        top.pack(fill="x")
        ttk.Label(top, text="xv6 Live Dashboard",
                  font=("Segoe UI", 17, "bold")).pack(side="left")
        self.status = tk.StringVar(value="QEMU stopped")
        ttk.Label(top, textvariable=self.status).pack(side="left", padx=18)
        ttk.Button(top, text="Start QEMU", command=self.start_qemu).pack(side="right", padx=4)
        ttk.Button(top, text="Stop QEMU", command=self.stop_qemu).pack(side="right", padx=4)

        actions = ttk.LabelFrame(self.root, text="Run module tests", padding=8)
        actions.pack(fill="x", padx=10, pady=(0, 8))
        for label, command in [
            ("MLFQ Test", "mlfqtest"),
            ("FPU Test", "fputest"),
            ("ASID Test", "asidtest"),
            ("Trace Demo", "trace 32 ls"),
            ("System Info", "sysinfo"),
            ("Process List", "ps"),
        ]:
            ttk.Button(actions, text=label,
                       command=lambda c=command: self.send_command(c)).pack(side="left", padx=4)

        self.tabs = ttk.Notebook(self.root)
        self.tabs.pack(fill="both", expand=True, padx=10, pady=6)

        self.overview = ttk.Frame(self.tabs, padding=12)
        self.tabs.add(self.overview, text="Overview")
        self._build_overview()

        self.mlfq_tab = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(self.mlfq_tab, text="MLFQ")
        self.mlfq_tree = self._tree(self.mlfq_tab,
            ("pid", "name", "event", "queue", "nice", "ticks"),
            ("PID", "Process", "Event", "Queue", "Nice", "CPU ticks"))

        self.sys_tab = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(self.sys_tab, text="Trace / Sysinfo / PS")
        self.sys_summary = ttk.Label(self.sys_tab, text="Free memory: —     Active processes: —",
                                     font=("Segoe UI", 11, "bold"))
        self.sys_summary.pack(anchor="w", pady=(0, 8))
        self.proc_tree = self._tree(self.sys_tab, ("pid", "state", "name"),
                                    ("PID", "State", "Process"))
        self.trace_tree = self._tree(self.sys_tab, ("pid", "call", "result"),
                                     ("PID", "System call", "Return value"))
        ttk.Label(self.sys_tab, text="Process snapshot (from `ps`)").pack(anchor="w")
        ttk.Label(self.sys_tab, text="Recent traced system calls").pack(anchor="w")

        self.fpu_tab = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(self.fpu_tab, text="FPU")
        self.fpu_tree = self._tree(self.fpu_tab,
            ("kind", "pid", "name", "f0", "f10", "fcsr"),
            ("Operation", "PID", "Process", "F0", "F10", "FCSR"))

        self.asid_tab = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(self.asid_tab, text="ASID / TLB")
        self.asid_info = ttk.Label(self.asid_tab,
            text="Waiting for kernel ASID capability report...",
            font=("Segoe UI", 11, "bold"))
        self.asid_info.pack(anchor="w", pady=(0, 8))
        self.asid_tree = self._tree(self.asid_tab,
            ("pid", "asid", "generation", "action"),
            ("PID", "ASID", "Generation", "TLB action"))

        ttk.Label(self.asid_tab,
                  text="Concurrent Process ASID Assignments",
                  font=("Segoe UI", 11, "bold")).pack(anchor="w", pady=(14, 4))

        self.asid_process_tree = self._tree(
            self.asid_tab,
            ("pid", "asid", "generation", "status"),
            ("Process PID", "Assigned ASID", "Generation", "Status")
        )
        self.console_tab = ttk.Frame(self.tabs, padding=8)
        self.tabs.add(self.console_tab, text="Serial Console")
        self.console = tk.Text(self.console_tab, wrap="none", height=24,
                               bg="#101820", fg="#d8e6ef", insertbackground="white")
        self.console.pack(fill="both", expand=True)
        entryrow = ttk.Frame(self.console_tab)
        entryrow.pack(fill="x", pady=(8, 0))
        self.command = tk.StringVar()
        entry = ttk.Entry(entryrow, textvariable=self.command)
        entry.pack(side="left", fill="x", expand=True)
        entry.bind("<Return>", lambda _e: self._send_entry())
        ttk.Button(entryrow, text="Send", command=self._send_entry).pack(side="left", padx=5)

    def _build_overview(self):
        cards = ttk.Frame(self.overview)
        cards.pack(fill="x", pady=12)
        self.memory_card = self._metric(cards, "Free physical memory", "—")
        self.process_card = self._metric(cards, "Active processes", "—")
        self.asid_card = self._metric(cards, "ASID support", "Checking...")
        self.event_card = self._metric(cards, "Kernel events received", "0")
        ttk.Label(self.overview,
            text=("Use the test buttons above to generate real xv6 activity. "
                  "The dashboard reads the QEMU UART; it does not simulate kernel results."),
            wraplength=900).pack(anchor="w", pady=18)

    def _metric(self, parent, title, initial):
        frame = ttk.LabelFrame(parent, text=title, padding=18)
        frame.pack(side="left", fill="both", expand=True, padx=7, pady=8)

        value = tk.StringVar(value=initial)

        ttk.Label(
            frame,
            textvariable=value,
            font=("Segoe UI", 19, "bold"),
            foreground="#1d4ed8"
        ).pack(pady=8)

        return value
    def _tree(self, parent, columns, headings):
        tree = ttk.Treeview(parent, columns=columns, show="headings", height=11)
        for col, heading in zip(columns, headings):
            tree.heading(col, text=heading)
            tree.column(col, width=125, anchor="w")
        tree.pack(fill="both", expand=True, pady=5)
        return tree

    def start_qemu(self):
        if self.proc and self.proc.poll() is None:
            return
        self.status.set("Building and starting QEMU...")
        self._append("Starting: make qemu-gui CPUS=1\n")
        try:
            self.proc = subprocess.Popen(
                ["make", "qemu-gui", "CPUS=1"], cwd=ROOT,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, bufsize=1
            )
        except Exception as exc:
            self.status.set("Could not start QEMU")
            messagebox.showerror("Start failed", str(exc))
            return
        threading.Thread(target=self._build_reader, daemon=True).start()
        threading.Thread(target=self._connect_serial, daemon=True).start()

    def _build_reader(self):
        if not self.proc or not self.proc.stdout:
            return
        for line in self.proc.stdout:
            self.events.put(("build", line))

    def _connect_serial(self):
        deadline = time.time() + 40
        while time.time() < deadline and self.proc and self.proc.poll() is None:
            try:
                sock = socket.create_connection((HOST, PORT), timeout=1)
                sock.settimeout(0.25)
                self.sock = sock
                self.running = True
                self.events.put(("status", "Connected to QEMU serial"))
                self.reader = threading.Thread(target=self._serial_reader, daemon=True)
                self.reader.start()
                return
            except OSError:
                time.sleep(0.4)
        self.events.put(("status", "QEMU serial connection not available"))

    def _serial_reader(self):
        pending = b""
        while self.running and self.sock:
            try:
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                pending += chunk
                while b"\n" in pending:
                    raw, pending = pending.split(b"\n", 1)
                    self.events.put(("serial", raw.decode("utf-8", errors="replace") + "\n"))
            except socket.timeout:
                continue
            except OSError:
                break
        if pending:
            self.events.put(("serial", pending.decode("utf-8", errors="replace")))
        self.events.put(("status", "Serial connection closed"))

    def send_command(self, command):
        if not command:
            return
        if not self.sock:
            self._append("Not connected. Start QEMU first.\n")
            return
        try:
            self.sock.sendall((command.strip() + "\n").encode())
            self._append("$ " + command.strip() + "\n")
            self.tabs.select(self.console_tab)
        except OSError as exc:
            self._append("Serial send failed: " + str(exc) + "\n")

    def _send_entry(self):
        value = self.command.get()
        self.command.set("")
        self.send_command(value)

    def _append(self, text):
        self.console.insert("end", text)
        self.console.see("end")

    def _drain_events(self):
        try:
            while True:
                kind, value = self.events.get_nowait()
                if kind == "serial":
                    self._append(value)
                    self._parse_line(value)
                elif kind == "build":
                    self._append(value)
                elif kind == "status":
                    self.status.set(value)
        except queue.Empty:
            pass
        self.event_card.set(str(sum(len(t.get_children()) for t in
            (self.mlfq_tree, self.trace_tree, self.fpu_tree, self.asid_tree))))
        self.root.after(100, self._drain_events)

    def _parse_line(self, line):
        m = re.search(r"\[ASID\] hardware_max=(\d+) required=(\d+) enabled=(\d+)", line)
        if m:
            enabled = m.group(3) == "1"
            label = "Enabled" if enabled else "Unavailable (safe fallback)"
            self.asid_info.config(text=f"Hardware ASID maximum: {m.group(1)} | Required: {m.group(2)} | {label}")
            self.asid_card.set(label)
            return
        m = re.search(
            r"\[ASID TEST\] PID=(\d+) ASID=(\d+) GENERATION=(\d+)",
            line
        )
        if m:
            pid, asid, generation = m.groups()

            existing = self.asid_process_tree.get_children()
            already_added = any(
                self.asid_process_tree.item(item, "values")[0] == pid
                for item in existing
            )

            if not already_added:
                self.asid_process_tree.insert(
                    "", "end",
                    values=(pid, asid, generation, "Assigned")
                )
            return
        m = re.search(r"\[ASID\] pid=(\d+) asid=(\d+) generation=(\d+) action=([^\s]+)", line)
        if m:
            self.asid_tree.insert("", "end", values=m.groups())
            return

        m = re.search(r"\[MLFQ\] pid=(\d+) name=([^ ]+) event=([^ ]+) queue=([^ ]+) nice=(-?\d+) total_ticks=(\d+)", line)
        if m:
            self.mlfq_tree.insert("", "end", values=m.groups())
            return
        if "[MLFQ] event=priority-boost" in line:
            self.mlfq_tree.insert("", "end", values=("-", "-", "priority-boost", "-", "-", "-"))
            return
        m = re.search(r"\[MLFQ\] pid=(\d+) name=([^ ]+) event=demote queue=([^ ]+) nice=(-?\d+) total_ticks=(\d+)", line)
        if m:
            pid, name, queue_name, nice, ticks = m.groups()
            self.mlfq_tree.insert("", "end", values=(pid, name, "demote", queue_name, nice, ticks))
            return

        m = re.search(r"\[FPU (SAVE|RESTORE)\] pid=(\d+) name=([^ ]+) F0=(\S+) F10=(\S+) FCSR=(\S+)", line)
        if m:
            self.fpu_tree.insert("", "end", values=m.groups())
            return

        m = re.search(r"(\d+): syscall ([a-zA-Z0-9_]+) -> (-?\d+)", line)
        if m:
            self.trace_tree.insert("", "end", values=m.groups())
            return

        m = re.search(r"Free memory: (\d+) bytes", line)
        if m:
            self.sysinfo["memory"] = f"{int(m.group(1)):,} bytes"
        m = re.search(r"Active processes: (\d+)", line)
        if m:
            self.sysinfo["processes"] = m.group(1)
        self.sys_summary.config(
            text=f"Free memory: {self.sysinfo['memory']}     Active processes: {self.sysinfo['processes']}"
        )
        self.memory_card.set(self.sysinfo["memory"])
        self.process_card.set(self.sysinfo["processes"])

        # Rows emitted by the `ps` user command: PID STATE NAME.
        m = re.match(r"^\s*(\d+)\s+(USED|SLEEPING|RUNNABLE|RUNNING|ZOMBIE)\s+([A-Za-z0-9_./-]+)\s*$", line)
        if m:
            self.proc_tree.insert("", "end", values=m.groups())

    def stop_qemu(self):
        self.running = False
        if self.sock:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        self.status.set("QEMU stopped")

    def close(self):
        self.stop_qemu()
        self.root.destroy()


if __name__ == "__main__":
    window = tk.Tk()
    app = XV6Dashboard(window)
    window.mainloop()
