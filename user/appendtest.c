#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define LARGE   8192
#define RECORDS 10

static unsigned char record[LARGE];
static unsigned char contents[2 * RECORDS * LARGE + 1];

static void
writer(int id, int size, int gate)
{
  char start;
  int fd = open("large.log", O_WRONLY | O_APPEND);

  if (fd < 0 || read(gate, &start, 1) != 1)
    exit(1);

  for (int i = 0; i < RECORDS; i++) {
    // Each record has its own byte value so the reader can detect splits.
    memset(record, 1 + id * RECORDS + i, size);
    if (write(fd, record, size) != size)
      exit(1);
  }

  close(fd);
  exit(0);
}

static int
run(int second)
{
  int fd = open("large.log", O_CREATE | O_TRUNC | O_WRONLY);
  int gate[2], children = 0, bad = 0;

  if (fd < 0)
    return -1;
  close(fd);

  if (pipe(gate) < 0)
    return -1;

  for (int id = 0; id < 2; id++) {
    int pid = fork();
    if (pid < 0)
      break;
    if (pid == 0)
      writer(id, id == 0 ? LARGE : second, gate[0]);
    children++;
  }

  // Give each writer one byte so both can start appending.
  write(gate[1], "xx", 2);
  close(gate[1]);
  close(gate[0]);

  for (int i = 0; i < children; i++) {
    int status;
    if (wait(&status) < 0 || status != 0)
      bad = 1;
  }

  fd = open("large.log", O_RDONLY);
  if (fd < 0)
    return -1;

  int n = 0, r = 0;
  while (n < sizeof(contents) &&
         (r = read(fd, contents + n, sizeof(contents) - n)) > 0)
    n += r;

  close(fd);
  unlink("large.log");

  if (r < 0 || bad || children != 2 || n != RECORDS * (LARGE + second))
    return -1;

  int next[2] = {0, 0};
  for (int off = 0; off < n;) {
    int tag = contents[off];
    int id = tag > RECORDS;
    int size = id == 0 ? LARGE : second;

    if (next[id] >= RECORDS || tag != 1 + id * RECORDS + next[id] ||
        off + size > n)
      return -1;

    for (int j = 0; j < size; j++) {
      if (contents[off + j] != tag)
        return -1;
    }

    next[id]++;
    off += size;
  }

  return next[0] == RECORDS && next[1] == RECORDS ? 0 : -1;
}

int
main(void)
{
  int a = run(LARGE);
  int b = run(16);

  printf("8192 + 8192: %s\n", a ? "FAIL" : "PASS");
  printf("8192 + 16: %s\n", b ? "FAIL" : "PASS");
  exit(a || b);
}