// The jobs that schedbench runs.
// arrive: when the job shows up, in ticks after the start.
// cpu:    for a CPU job, how much work it does (about 1 unit = 1 tick).
//         for an interactive job, how many times it wakes up.
// interactive: 1 = sleeps, does a tiny bit of work, sleeps again.
struct job {
  int arrive, cpu, interactive;
};

struct job jobs[] = {
    {0, 40, 0},  {0, 25, 0},  {0, 20, 1},  {2, 4, 0},   {5, 60, 0},
    {8, 6, 0},   {10, 20, 1}, {12, 15, 0}, {20, 3, 0},  {25, 30, 0},
    {30, 20, 1}, {35, 5, 0},  {45, 8, 0},
};

// Results of the ORIGINAL xv6 scheduler on these jobs (score = 100).
#define BASE_TURN 8979
#define BASE_RESP 164
#define BASE_INTER 11355
#define BASE_WORST 801
