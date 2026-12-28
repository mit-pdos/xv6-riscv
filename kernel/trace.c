// Registro de eventos de planificacion en un bufer circular.
//
// Sincronizacion: trace.lock es un candado hoja. Se puede tomar teniendo
// p->lock o mlfq.lock, y mientras se tiene no se toma ningun otro. La
// impresion se hace sin trace.lock para no dejar las interrupciones
// apagadas (y perder ticks) mientras se escribe en la consola.

#include "types.h"
#include "param.h"
#include "riscv.h"
#include "spinlock.h"
#include "trace.h"
#include "defs.h"

#if TRACE

struct event {
  uint tick;
  int pid;
  int used;
  uchar ev, reason;
  char from, to; // nivel de cola, -1 si no aplica
};

static struct {
  struct spinlock lock;
  struct event buf[TRACE_NEVENT];
  uint head;    // eventos escritos
  uint tail;    // eventos ya impresos
  uint dropped; // descartados por bufer lleno
  int dumping;
} trace;

static char *evname[] = {
  "CREATE", "DISPATCH", "OUT", "DEMOTE", "ROTATE",
  "BOOST", "BLOCK", "WAKEUP", "EXIT",
};

static char *reasonname[] = {
  "FORK", "SCHED", "QUANTUM", "PREEMPT", "BOOST",
  "BLOCK", "EXIT", "TICK", "WAKEUP", "KILL",
};

void
trace_init(void)
{
  initlock(&trace.lock, "trace");
}

void
trace_event(int ev, int pid, int from, int to, int used, int reason)
{
#ifndef SCHED_MLFQ
  from = to = -1; // en RR no hay colas de prioridad
#endif
  acquire(&trace.lock);
  if (trace.head - trace.tail == TRACE_NEVENT) {
    trace.dropped++;
  } else {
    struct event *e = &trace.buf[trace.head % TRACE_NEVENT];
    // lectura sin tickslock: tomarlo aqui invertiria el orden de candados.
    e->tick = __atomic_load_n(&ticks, __ATOMIC_RELAXED);
    e->pid = pid;
    e->used = used;
    e->ev = ev;
    e->reason = reason;
    e->from = from;
    e->to = to;
    trace.head++;
  }
  release(&trace.lock);
}

static char *
qname(int level)
{
  static char *names[] = {"Q0", "Q1", "Q2"};
  return level < 0 ? "NA" : names[level];
}

// Imprime los eventos pendientes. Se llama sin candados tomados.
void
trace_dump(void)
{
  acquire(&trace.lock);
  if (trace.dumping) {
    release(&trace.lock);
    return;
  }
  trace.dumping = 1;
  uint end = trace.head;
  release(&trace.lock);

  printk("--- TRAZA INICIO ---\n");
  while (trace.tail != end) {
    // la entrada no se sobrescribe mientras tail no avance.
    struct event e = trace.buf[trace.tail % TRACE_NEVENT];
    printk("tick=%u policy=%s pid=%d event=%s from=%s to=%s used=%d reason=%s\n",
           e.tick, POLICY, e.pid, evname[e.ev], qname((signed char)e.from),
           qname((signed char)e.to), e.used, reasonname[e.reason]);
    acquire(&trace.lock);
    trace.tail++;
    release(&trace.lock);
  }

  acquire(&trace.lock);
  uint dropped = trace.dropped;
  trace.dropped = 0;
  trace.dumping = 0;
  release(&trace.lock);
  printk("--- TRAZA FIN perdidos=%u ---\n", dropped);
}

#endif
