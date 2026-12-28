#!/usr/bin/env python3
"""Reconstruye las colas MLFQ a partir de un log con TRACE=1 y comprueba las reglas.

Uso: python3 scripts/verificar_traza.py evidencias/evidencia_mlfq.log
"""
import re, sys

QUANTUM = {"Q0": 5, "Q1": 10, "Q2": 15}
line_re = re.compile(r"^tick=(\d+) policy=MLFQ pid=(\d+) event=(\w+) from=(\w+) "
                     r"to=(\w+) used=(\d+) reason=(\w+)")

queues = {q: [] for q in QUANTUM}
level, used, running = {}, {}, None
errors, count, boost_tick = [], 0, None

def check(cond, msg):
    if not cond:
        errors.append("linea %d: %s" % (n, msg))

def remove(pid):
    for q in queues.values():
        if pid in q:
            q.remove(pid)

for n, line in enumerate(open(sys.argv[1], errors="replace"), 1):
    if "TRAZA FIN" in line:
        check(line.strip().endswith("perdidos=0 ---"), "se perdieron eventos")
    m = line_re.match(line)
    if not m:
        continue
    tick, pid, ev, src, dst, u, why = m.groups()
    tick, pid, u = int(tick), int(pid), int(u)
    count += 1
    if ev == "CREATE":
        check(src == "Q0" and u == 0, "proceso nuevo fuera de Q0 o con consumo")
        level[pid], used[pid] = "Q0", 0
        queues["Q0"].append(pid)
    elif ev == "DISPATCH":
        expected = next((q[0] for q in queues.values() if q), None)
        check(expected == pid, "se despacho %d y tocaba %s" % (pid, expected))
        check(u == used[pid] and src == level[pid], "no conservo nivel/consumo")
        remove(pid)
        running = pid
    elif ev == "BOOST":
        check(tick % 100 == 0, "boost fuera de un multiplo de 100")
        if boost_tick != tick:
            queues["Q0"] += queues["Q1"] + queues["Q2"]
            queues["Q1"], queues["Q2"] = [], []
            boost_tick = tick
        level[pid], used[pid] = "Q0", 0
    elif ev in ("DEMOTE", "ROTATE"):
        check(u == QUANTUM[src], "quantum de %s con used=%d" % (src, u))
        check(dst == {"Q0": "Q1", "Q1": "Q2", "Q2": "Q2"}[src], "destino incorrecto")
    elif ev == "WAKEUP":
        check(u == used[pid] and src == level[pid], "despertar cambio nivel/consumo")
        queues[level[pid]].append(pid)
    elif ev == "OUT":
        check(running == pid, "salio %d sin estar en ejecucion" % pid)
        running = None
        if why == "QUANTUM":
            level[pid], used[pid] = dst, 0
            queues[dst].append(pid)
        elif why == "BOOST":
            level[pid], used[pid] = "Q0", 0
            queues["Q0"].append(pid)
        elif why == "PREEMPT":
            check(any(queues[q] for q in queues if q < src), "desalojo sin motivo")
            used[pid] = u
            queues[src].insert(0, pid)
        elif why == "BLOCK":
            used[pid] = u
            check(u < QUANTUM[src], "consumo mayor que el quantum")
        elif why == "EXIT":
            remove(pid)

print("eventos revisados: %d, errores: %d" % (count, len(errors)))
for e in errors[:20]:
    print(" ", e)
sys.exit(1 if errors or not count else 0)
