// Trazas de planificacion (make ... TRACE=1).
//
// Los eventos se guardan en un bufer en memoria y se imprimen cuando
// termina un comando lanzado desde la consola. Asi no se mezclan con la
// salida de los programas ni se imprime dentro del planificador.

#define TRACE_NEVENT 16384 // capacidad del bufer

enum trace_ev {
  EV_CREATE, EV_DISPATCH, EV_OUT, EV_DEMOTE, EV_ROTATE,
  EV_BOOST, EV_BLOCK, EV_WAKEUP, EV_EXIT,
};

enum trace_reason {
  R_FORK, R_SCHED, R_QUANTUM, R_PREEMPT, R_BOOST,
  R_BLOCK, R_EXIT, R_TICK, R_WAKEUP, R_KILL,
};

#ifdef SCHED_MLFQ
#define POLICY "MLFQ"
#else
#define POLICY "RR"
#endif

#if TRACE
void trace_init(void);
void trace_event(int ev, int pid, int from, int to, int used, int reason);
void trace_dump(void);
#else
#define trace_init() ((void)0)
static inline void
trace_event(int ev, int pid, int from, int to, int used, int reason)
{
}
#define trace_dump() ((void)0)
#endif
