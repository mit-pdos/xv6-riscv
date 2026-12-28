#!/usr/bin/env python3
"""Tabla comparativa (Markdown) a partir de los dos logs de tiempos.

Uso: python3 scripts/tabla.py evidencias/tiempos_rr.log evidencias/tiempos_mlfq.log
"""
import re, sys

def leer(path):
    text = open(path, errors="replace").read()
    jobs = re.findall(r"trabajo=(\d) pid=(\d+) unidades=(\d+)", text)
    res = {m[0]: m[1:] for m in re.findall(
        r"RESUMEN policy=\w+ pid=(\d+) name=mlfqtest t_creacion=(\d+) "
        r"t_terminacion=(\d+) tiempo_sistema=(\d+) ticks_cpu=(\d+)", text)}
    return {int(j): (int(u), *map(int, res[p])) for j, p, u in jobs}

rr, ml = leer(sys.argv[1]), leer(sys.argv[2])
print("| Trabajo | Unidades | RR (ticks) | MLFQ (ticks) | MLFQ − RR |")
print("|---|---|---|---|---|")
for j in (1, 2, 3):
    print("| %d | %d | %d | %d | %+d |" % (j, rr[j][0], rr[j][3], ml[j][3], ml[j][3] - rr[j][3]))
print("\n| Política | Trabajo | t_creacion | t_terminacion | tiempo_sistema | ticks de CPU |")
print("|---|---|---|---|---|---|")
for name, d in (("RR", rr), ("MLFQ", ml)):
    for j in (1, 2, 3):
        print("| %s | %d | %d | %d | %d | %d |" % (name, j, *d[j][1:]))
