// Parametros del planificador Multi-Level Feedback Queue.
#define NQUEUE 3       // colas Q0 (alta), Q1 (media) y Q2 (baja)
#define Q0_TICKS 5     // quantum de cada cola, en ticks de CPU
#define Q1_TICKS 10
#define Q2_TICKS 15
#define BOOST_TICKS 100 // periodo de la recuperacion de prioridad
