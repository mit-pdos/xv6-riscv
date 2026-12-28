# Implementación y evaluación de MLFQ en XV6

## 1. Integrantes y contribuciones

| Nombre | Responsabilidades |
|---|---|
| Wilson Pinto Cordoba 2521251 | Parte 1: preparación del entorno de compilación cruzada en Linux Mint, configuración de QEMU con una sola CPU virtual, verificación del comportamiento Round-Robin original y propuesta técnica de cambios en `proc.h`, `proc.c` y `trap.c`. Redacción y consolidación del informe y de `reporte.md`. |
| Luvian Estiven Parra Rendón 2518972 | Parte 2: implementación de MLFQ en XV6 (colas, `schedtick`, boost), trazas de planificación, programa de prueba `mlfqtest`, scripts de verificación y comparación contra RR. En la Parte 1: contraste de las reglas con el ciclo de estados de los procesos y diseño de los nueve escenarios de verificación. |

## 2. Entorno y versiones

| Dato | Valor |
|---|---|
| Repositorio oficial | https://github.com/mit-pdos/xv6-riscv |
| Commit base | `fa2ddcb7ca87a77af579380a6eafd5aff163b44f` (30-10-2026) |
| QEMU | 8.2.2 |
| Compilador | riscv64-linux-gnu-gcc 13.3.0 (Ubuntu 24.04) |
| Anfitrión | Ubuntu 24.04, Linux 6.18, Intel Xeon 2.30 GHz (1 núcleo) |
| CPU virtual | 1 (`CPUS=1`) |

Un tick es una interrupción del temporizador (cada 1 000 000 de unidades de
`time` en `clockintr`). Como avanza con el reloj y no con las instrucciones,
los ticks que consume un mismo cálculo dependen del anfitrión y varían entre
ejecuciones.

## 3. Reglas y parámetros

| Regla (enunciado) | Implementación |
|---|---|
| Colas Q0/Q1/Q2 con 5/10/15 ticks (3.1) | `kernel/mlfq.h` |
| Proceso nuevo al final de Q0 con consumo 0 (3.2) | `allocproc`, `setrunnable` |
| Mayor prioridad primero y RR dentro de la cola (3.2) | `mlfq_dequeue`, `mlfq_enqueue` |
| Descenso al agotar el quantum; Q2 rota (3.3) | `schedtick` |
| Bloqueo y despertar conservan nivel y consumo (3.4) | `sleep`, `wakeup` no tocan `qlevel` ni `qused` |
| Boost cada 100 ticks desde el arranque (3.5) | `schedtick`, `mlfq_boost` |
| Desalojo en la siguiente interrupción; el desplazado queda al frente (3.6) | `mlfq_higher_ready`, `mlfq_enqueue(p, 1)` |

Si coinciden boost y fin de quantum, se cuenta el tick y se aplica solo el boost.
RR conserva el recorrido de la tabla de procesos y el `yield()` en cada tick del
XV6 original.

## 4. Diseño e implementación

Cada `struct proc` tiene `qlevel`, `qused` y `qnext`. Las tres colas son listas
enlazadas protegidas por `mlfq.lock`. Un proceso está en una cola solo si es
`RUNNABLE` y el planificador aún no lo ha sacado.

La medición usa `tcreate` (tick de creación) y `cputicks` (ticks cargados
mientras ejecutaba).

**Trazas.** `trace_event` guarda cada evento en un búfer circular de 16 384
entradas. El búfer se imprime cuando termina un proceso hijo directo de `sh`,
es decir, al acabar un comando. Así la salida del kernel no se mezcla con la del
programa ni se escribe en consola desde el planificador. Si el búfer se llena,
los eventos nuevos se descartan y se informa en `perdidos=N`.

**Sincronización.** El orden de candados es `p->lock` → `mlfq.lock` →
`trace.lock`. `trace.lock` es un candado hoja. `ticks` se lee atómicamente sin
`tickslock`, porque `clockintr` ya toma `tickslock` antes que `p->lock`. El
volcado imprime sin `trace.lock`, para no mantener apagadas las interrupciones.

| Archivo | Cambio | Finalidad |
|---|---|---|
| `Makefile` | modificado | `SCHEDULER`, `TRACE`, `mlfq.o`, `trace.o`, `_mlfqtest` |
| `kernel/mlfq.h`, `kernel/mlfq.c` | nuevos | Parámetros y colas; registro del boost |
| `kernel/trace.h`, `kernel/trace.c` | nuevos | Eventos, búfer y volcado |
| `kernel/proc.h` | modificado | Campos de planificación y medición |
| `kernel/proc.c` | modificado | Planificadores, `schedtick`, puntos de traza y resumen en `kexit` |
| `kernel/trap.c` | modificado | La interrupción del temporizador llama a `schedtick` |
| `kernel/defs.h` | modificado | Prototipos |
| `kernel/main.c` | modificado | Muestra planificador, parámetros y `TRACE` al arrancar |
| `user/mlfqtest.c` | nuevo | Prueba intensiva en CPU (código del enunciado) |
| `scripts/capturar.py` | nuevo | Compila, ejecuta un comando y guarda el log |
| `scripts/verificar_traza.py` | nuevo | Comprueba las reglas sobre un log MLFQ |
| `scripts/tabla.py` | nuevo | Genera la tabla de tiempos |

| Evento | Dónde se registra |
|---|---|
| `CREATE` | `userinit`, `kfork` |
| `DISPATCH` | `scheduler` |
| `OUT` | `schedtick`, `sleep`, `kexit` |
| `DEMOTE`, `ROTATE` | `schedtick` |
| `BOOST` | `mlfq_boost` (listos), `schedtick` (en ejecución) |
| `BLOCK`, `WAKEUP` | `sleep`; `wakeup` y `kkill` |
| `EXIT` | `kexit` |

Código principal: [`mlfq.c`](kernel/mlfq.c), [`proc.c`](kernel/proc.c),
[`trace.c`](kernel/trace.c), [`Makefile`](Makefile).

`used` es el consumo del quantum antes de reiniciarlo. En RR, las colas se
muestran como `NA` y `used` cuenta los ticks del turno actual.

## 5. Compilación y ejecución

Desde la raíz, en el anfitrión. Siempre se hace `make clean` al cambiar
`SCHEDULER` o `TRACE`.

```sh
mkdir -p evidencias
make clean
make qemu CPUS=1 SCHEDULER=MLFQ TRACE=1 2>&1 | tee evidencias/evidencia_mlfq.log
make clean
make qemu CPUS=1 SCHEDULER=RR TRACE=1 2>&1 | tee evidencias/evidencia_rr.log
make clean
make qemu CPUS=1 SCHEDULER=MLFQ TRACE=0 2>&1 | tee evidencias/tiempos_mlfq.log
make clean
make qemu CPUS=1 SCHEDULER=RR TRACE=0 2>&1 | tee evidencias/tiempos_rr.log
```

En cada arranque, dentro de XV6: `mlfqtest 1000`. Para salir: `Ctrl-a`, `x`.
Los logs van en `evidencias/` porque `make clean` borra los `*.log` de la raíz.

Alternativa automática y comprobaciones:

```sh
python3 scripts/capturar.py MLFQ 1 evidencias/evidencia_mlfq.log "mlfqtest 1000"
python3 scripts/verificar_traza.py evidencias/evidencia_mlfq.log
python3 scripts/tabla.py evidencias/tiempos_rr.log evidencias/tiempos_mlfq.log
```

Sin `SCHEDULER` se usa RR. El arranque muestra `planificador: RR` o
`planificador: MLFQ (...)`. Un valor inválido detiene la construcción:

```
*** SCHEDULER='FIFO' no es valido; use SCHEDULER=RR o SCHEDULER=MLFQ.  Stop.
```

## 6. Prueba

**Objetivo.** Ejecutar tres hijos con trabajo 1:2:4, liberados a la vez por una
tubería (`user/mlfqtest.c`).

**Calibración** (MLFQ, TRACE=1):

| base | Observado |
|---|---|
| 100 | Los hijos terminan en 3 a 13 ticks de CPU; no llegan a Q2 |
| 500 | Llegan a Q2; el boost del tick 100 solo afecta a un hijo |
| 700 | El boost afecta a dos hijos |
| **1000** | Los tres llegan a Q2 y rotan; el boost afecta a los tres |

**Parámetro final: `base = 1000`.** PID: 4 (1000 unidades), 5 (2000), 6 (4000).
Fragmentos de [`evidencia_mlfq.log`](evidencias/evidencia_mlfq.log):

**Alternancia en Q0 y descenso Q0 → Q1.** Cada hijo usa sus 5 ticks y entra el
siguiente.

```
tick=11 policy=MLFQ pid=4 event=DISPATCH from=Q0 to=Q0 used=0 reason=SCHED
tick=16 policy=MLFQ pid=4 event=DEMOTE from=Q0 to=Q1 used=5 reason=QUANTUM
tick=16 policy=MLFQ pid=5 event=DISPATCH from=Q0 to=Q0 used=0 reason=SCHED
tick=21 policy=MLFQ pid=5 event=DEMOTE from=Q0 to=Q1 used=5 reason=QUANTUM
tick=26 policy=MLFQ pid=6 event=DEMOTE from=Q0 to=Q1 used=5 reason=QUANTUM
```

**Descenso Q1 → Q2** de los tres, con 10 ticks exactos.

```
tick=36 policy=MLFQ pid=4 event=DEMOTE from=Q1 to=Q2 used=10 reason=QUANTUM
tick=46 policy=MLFQ pid=5 event=DEMOTE from=Q1 to=Q2 used=10 reason=QUANTUM
tick=56 policy=MLFQ pid=6 event=DEMOTE from=Q1 to=Q2 used=10 reason=QUANTUM
```

**Rotación en Q2** tras 15 ticks.

```
tick=71 policy=MLFQ pid=4 event=ROTATE from=Q2 to=Q2 used=15 reason=QUANTUM
tick=71 policy=MLFQ pid=5 event=DISPATCH from=Q2 to=Q2 used=0 reason=SCHED
```

**Boost en el tick 100.** Los dos listos (4 y 5) pasan primero a Q0 y el que
ejecutaba (6) queda al final. Después se despacha el 4.

```
tick=100 policy=MLFQ pid=4 event=BOOST from=Q2 to=Q0 used=0 reason=BOOST
tick=100 policy=MLFQ pid=5 event=BOOST from=Q2 to=Q0 used=0 reason=BOOST
tick=100 policy=MLFQ pid=6 event=BOOST from=Q2 to=Q0 used=14 reason=BOOST
tick=100 policy=MLFQ pid=4 event=DISPATCH from=Q0 to=Q0 used=0 reason=SCHED
```

**Terminación** de los tres.

```
tick=102 policy=MLFQ pid=4 event=EXIT from=Q0 to=Q0 used=2 reason=EXIT
tick=169 policy=MLFQ pid=5 event=EXIT from=Q2 to=Q2 used=7 reason=EXIT
tick=240 policy=MLFQ pid=6 event=EXIT from=Q2 to=Q2 used=10 reason=EXIT
```

**RR** ([`evidencia_rr.log`](evidencias/evidencia_rr.log)): turnos de un tick,
sin descensos ni boost.

```
tick=11 policy=RR pid=4 event=DISPATCH from=NA to=NA used=0 reason=SCHED
tick=12 policy=RR pid=4 event=OUT from=NA to=NA used=1 reason=TICK
tick=12 policy=RR pid=5 event=DISPATCH from=NA to=NA used=0 reason=SCHED
tick=13 policy=RR pid=5 event=OUT from=NA to=NA used=1 reason=TICK
```

| Regla | Esperado | Observado | ¿Cumple? |
|---|---|---|---|
| Alternancia en igual prioridad | 4, 5, 6 en orden | Ticks 11, 16, 21 | Sí |
| Descensos | Tras 5 y 10 ticks | `used=5` y `used=10` en los tres | Sí |
| Rotación en Q2 | Tras 15 ticks | Tick 71, `used=15` | Sí |
| Boost | Tick 100, listos y luego el que ejecuta | Orden 4, 5, 6 | Sí |
| Terminación | Terminan los tres | Ticks 102, 169, 240 | Sí |

`verificar_traza.py` reconstruyó las colas con los 244 eventos MLFQ del log sin
encontrar errores.

## 7. Comparación con RR

**Puntos de medición** (iguales en ambas políticas): `t_creacion` en `kfork`,
justo antes de poner listo al hijo; `t_terminacion` al entrar en `kexit`.
`tiempo_sistema = t_terminacion - t_creacion`. Incluye esperas, no solo CPU.

**Ejecución principal** (TRACE=0, `base=1000`, `t_creacion = 11` en todos):

| Trabajo | Unidades | RR: t_term / tiempo | MLFQ: t_term / tiempo | MLFQ − RR |
|---|---|---|---|---|
| 1 | 1000 | 116 / 105 | 103 / 92 | −13 |
| 2 | 2000 | 180 / 169 | 168 / 157 | −12 |
| 3 | 4000 | 246 / 235 | 247 / 236 | +1 |

**Cinco ejecuciones por política** (la principal y cuatro en
`evidencias/repeticiones/`, alternando RR y MLFQ; no se descartó ninguna):

| Trabajo | RR (ticks) | Mediana RR | MLFQ (ticks) | Mediana MLFQ | Diferencia |
|---|---|---|---|---|---|
| 1 | 105, 102, 96, 99, 108 | 102 | 92, 92, 91, 93, 105 | 92 | −10 |
| 2 | 169, 164, 160, 161, 172 | 164 | 157, 214, 159, 160, 163 | 160 | −4 |
| 3 | 235, 228, 222, 228, 237 | 228 | 236, 290, 233, 239, 235 | 236 | +8 |

**Análisis.**

- **Trabajo 1.** MLFQ lo termina antes en la mediana. En la traza, en el tick 71
  ya había usado 30 ticks (5+10+15). El boost del tick 100 lo dejó primero en
  Q0 y terminó en el 102, antes de que los otros recibieran más CPU. En RR
  comparte un tick de cada tres hasta el final.
- **Trabajo 2.** La diferencia es pequeña y los rangos se solapan; no permite
  afirmar una mejora.
- **Trabajo 3.** Es el último en terminar, así que su tiempo equivale
  aproximadamente al trabajo total de los tres. Cambiar el orden de ejecución
  no reduce ese total. La diferencia está dentro de la variación observada.
- **Variabilidad.** En la segunda repetición de MLFQ, los trabajos 2 y 3
  necesitaron muchos más ticks de CPU (92 y 165, frente a 65–68 y 131–138 en
  las demás). Como un tick mide tiempo, probablemente el anfitrión ejecutó más
  lento durante esa corrida.

MLFQ no conoce la duración de los trabajos, y aquí los tres son intensivos en
CPU, por lo que todos terminan descendiendo a Q2.

## 8. Limitaciones y problemas conocidos

- Un solo escenario, intensivo en CPU. No caracteriza cargas interactivas ni
  demuestra ausencia de inanición en general.
- La prueba obligatoria no produce desalojos por prioridad ni bloqueos con
  quantum parcial. Se comprobaron aparte con un programa temporal (no incluido)
  y `verificar_traza.py` no encontró errores; no forman parte de las evidencias.
- `exec` se verificó por inspección: no modifica `qlevel` ni `qused`.
- El consumo se muestrea en la interrupción: un proceso que se bloquea antes del
  tick no paga ese tramo y podría permanecer más tiempo en una cola alta.
- MLFQ solo admite una CPU.
- El resumen se imprime al salir cada proceso, también con `TRACE=0`; esa
  escritura y la instrumentación influyen en los tiempos.
- `usertests -q` pasó con RR y con MLFQ (`TRACE=0`).

## 9. Referencias y herramientas

- XV6 RISC-V: https://github.com/mit-pdos/xv6-riscv
- Libro de XV6, planificación: https://mit-pdos.github.io/xv6-riscv-book/sched.html
- OSTEP, MLFQ: https://research.cs.wisc.edu/wind/OSTEP/cpu-sched-mlfq.pdf
- `user/mlfqtest.c`: código de referencia del enunciado.
- Claude (Anthropic): instrumentación de trazas y medición, `mlfqtest` en el
  `Makefile`, calibración.
  - Parte 1 (exploración y reporte teórico):
  - Linux Mint 22.3, `riscv64-linux-gnu-gcc` 13.3.0, GNU ld 2.42, QEMU 8.2.2, GNU Make 4.3 y Git 2.43.0.
  - Gemini: diálogo socrático sobre MLFQ (prompt 1) y retroalimentación sobre la descripción del algoritmo.
  - Claude (Anthropic): borrador base del informe de la Parte 1 (análisis de ambigüedades, propuesta de cambios en XV6, escenarios de prueba), conversión del informe a Markdown y revisión del trabajo de la Parte 2. El contenido fue revisado y editado por los integrantes.
- GitHub: fork y entrega del repositorio.

## 10. Video de sustentación

https://drive.google.com/drive/folders/1r3IReldZ2MPu6VCl6gYqCdzNIHnM980-?usp=drive_link

