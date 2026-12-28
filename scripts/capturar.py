#!/usr/bin/env python3
"""Compila, arranca xv6, ejecuta un comando y guarda la consola en un log.

Uso (desde la raiz del repositorio):
  python3 scripts/capturar.py MLFQ 1 evidencias/evidencia_mlfq.log "mlfqtest 100"
"""
import os, select, subprocess, sys, time

if len(sys.argv) != 5:
    sys.exit(__doc__)
sched, trace, logname, command = sys.argv[1:]
opts = ["CPUS=1", "SCHEDULER=" + sched, "TRACE=" + trace]

subprocess.run(["make", "-s", "clean"], check=True)
subprocess.run(["make", "-s", "kernel/kernel", "fs.img"] + opts, check=True)

qemu = subprocess.Popen(["make", "qemu"] + opts, stdin=subprocess.PIPE,
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        start_new_session=True)
out = bytearray()

def wait_for(text, start, timeout):
    end = time.time() + timeout
    while out.find(text, start) < 0:
        if time.time() > end:
            raise TimeoutError("no aparecio %r" % text)
        if select.select([qemu.stdout], [], [], 0.5)[0]:
            data = os.read(qemu.stdout.fileno(), 65536)
            if not data:
                raise RuntimeError("QEMU termino antes de tiempo")
            out.extend(data)

try:
    wait_for(b"$ ", 0, 60)
    time.sleep(1)
    start = len(out)
    qemu.stdin.write((command + "\n").encode())
    qemu.stdin.flush()
    wait_for(b"$ ", start, 600)
finally:
    os.killpg(qemu.pid, 9)
    os.makedirs(os.path.dirname(logname) or ".", exist_ok=True)
    with open(logname, "wb") as f:
        f.write(out.replace(b"\r", b""))
print("guardado en", logname)
