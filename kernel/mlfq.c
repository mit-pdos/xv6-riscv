// Colas de procesos listos del planificador MLFQ.
//
// Un proceso esta en una cola si y solo si esta RUNNABLE y el
// planificador todavia no lo ha sacado para ejecutarlo.
//
// Sincronizacion: mlfq.lock protege las colas y, mientras un proceso
// esta encolado, sus campos qlevel, qused y qnext. Fuera de las colas
// qlevel y qused los protege p->lock.
// Orden de adquisicion: p->lock antes que mlfq.lock, nunca al reves.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "mlfq.h"
#include "trace.h"
#include "defs.h"

struct queue {
  struct proc *head;
  struct proc *tail;
};

static struct {
  struct spinlock lock;
  struct queue q[NQUEUE];
} mlfq;

static const int quantum[NQUEUE] = {Q0_TICKS, Q1_TICKS, Q2_TICKS};

void
mlfqinit(void)
{
  initlock(&mlfq.lock, "mlfq");
}

int
mlfq_quantum(int level)
{
  return quantum[level];
}

// Inserta p en la cola de su nivel: al final, o al frente si
// fue desalojado por un proceso de mayor prioridad.
// Se debe tener p->lock.
void
mlfq_enqueue(struct proc *p, int front)
{
  acquire(&mlfq.lock);
  struct queue *q = &mlfq.q[p->qlevel];
  if (q->head == 0) {
    p->qnext = 0;
    q->head = q->tail = p;
  } else if (front) {
    p->qnext = q->head;
    q->head = p;
  } else {
    p->qnext = 0;
    q->tail->qnext = p;
    q->tail = p;
  }
  release(&mlfq.lock);
}

// Saca el primer proceso de la cola no vacia de mayor prioridad.
// Devuelve 0 si no hay procesos listos.
struct proc *
mlfq_dequeue(void)
{
  struct proc *p = 0;

  acquire(&mlfq.lock);
  for (int i = 0; i < NQUEUE; i++) {
    struct queue *q = &mlfq.q[i];
    if (q->head) {
      p = q->head;
      q->head = p->qnext;
      if (q->head == 0)
        q->tail = 0;
      p->qnext = 0;
      break;
    }
  }
  release(&mlfq.lock);
  return p;
}

// Hay algun proceso listo con mayor prioridad que level?
int
mlfq_higher_ready(int level)
{
  int found = 0;

  acquire(&mlfq.lock);
  for (int i = 0; i < level; i++)
    if (mlfq.q[i].head)
      found = 1;
  release(&mlfq.lock);
  return found;
}

// Recuperacion de prioridad de los procesos listos: Q0, Q1 y Q2 se
// concatenan en ese orden en Q0 y sus contadores vuelven a cero.
// El proceso en ejecucion lo agrega al final quien llama.
void
mlfq_boost(void)
{
  acquire(&mlfq.lock);
  struct queue *q0 = &mlfq.q[0];
  for (int i = 1; i < NQUEUE; i++) {
    struct queue *q = &mlfq.q[i];
    if (q->head == 0)
      continue;
    if (q0->head == 0)
      q0->head = q->head;
    else
      q0->tail->qnext = q->head;
    q0->tail = q->tail;
    q->head = q->tail = 0;
  }
  for (struct proc *p = q0->head; p; p = p->qnext) {
    trace_event(EV_BOOST, p->pid, p->qlevel, 0, p->qused, R_BOOST);
    p->qlevel = 0;
    p->qused = 0;
  }
  release(&mlfq.lock);
}
