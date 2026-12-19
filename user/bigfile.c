#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/fs.h"
#include "user/user.h"

#define LCG_A 6364136223846793005ULL
#define LCG_C 1442695040888963407ULL
#define CHUNK (16 * BSIZE)

static uint64 want[CHUNK / 8];
static uint64 got[CHUNK / 8];
static uint64 state;

static void
fill(uint64 *p)
{
  for (int i = 0; i < CHUNK / 8; i++) {
    state = state * LCG_A + LCG_C;
    p[i] = state;
  }
}

static int
parsenum(const char *s, uint64 *out)
{
  uint64 v = 0;

  if (*s == 0)
    return -1;
  for (; *s; s++) {
    if (*s < '0' || *s > '9')
      return -1;
    uint64 d = *s - '0';
    if (v > (~0ULL - d) / 10)
      return -1;
    v = v * 10 + d;
  }
  *out = v;
  return 0;
}

static int
readfull(int fd, void *buf, int n)
{
  int total = 0;

  while (total < n) {
    int r = read(fd, (char *)buf + total, n - total);
    if (r < 0)
      return -1;
    if (r == 0)
      break;
    total += r;
  }
  return total;
}

static int
skip(int fd, uint64 n)
{
  while (n > 0) {
    int k = n < CHUNK ? n : CHUNK;
    if (readfull(fd, got, k) != k)
      return -1;
    n -= k;
  }
  return 0;
}

static int
do_create(char *path, uint64 size, uint64 seed)
{
  struct stat st;
  uint64 off = 0;
  int fd;

  if ((fd = open(path, O_CREATE | O_WRONLY | O_TRUNC)) < 0) {
    printf("bigfile: FAIL cannot create %s\n", path);
    return 1;
  }
  state = seed;
  while (off < size) {
    int n = size - off < CHUNK ? size - off : CHUNK;
    fill(want);
    if (write(fd, want, n) != n) {
      st.size = 0;
      fstat(fd, &st);
      printf("bigfile: FAIL write error at offset %lu, file size now %lu\n",
             off, st.size);
      close(fd);
      return 1;
    }
    off += n;
  }
  close(fd);
  printf("bigfile: OK created %s size %lu seed %lu\n", path, size, seed);
  return 0;
}

static int
do_check(char *path, uint64 size, uint64 seed)
{
  struct stat st;
  uint64 off = 0, limit;
  int fd, r;
  char extra;

  if ((fd = open(path, O_RDONLY)) < 0) {
    printf("bigfile: FAIL cannot open %s\n", path);
    return 1;
  }
  if (fstat(fd, &st) < 0 || st.type != T_FILE) {
    printf("bigfile: FAIL %s is not a regular file\n", path);
    close(fd);
    return 1;
  }
  limit = st.size < size ? st.size : size;
  state = seed;
  while (off < limit) {
    int n = limit - off < CHUNK ? limit - off : CHUNK;
    fill(want);
    if ((r = readfull(fd, got, n)) < 0) {
      printf("bigfile: FAIL read error at offset %lu\n", off);
      close(fd);
      return 1;
    }
    if (memcmp(got, want, r) != 0) {
      unsigned char *g = (unsigned char *)got, *w = (unsigned char *)want;
      int i = 0;
      while (g[i] == w[i])
        i++;
      printf("bigfile: FAIL content mismatch at offset %lu: expected 0x%x, got 0x%x\n",
             off + i, w[i], g[i]);
      close(fd);
      return 1;
    }
    if (r < n) {
      printf("bigfile: FAIL unexpected end of file at offset %lu, stat size %lu\n",
             off + r, st.size);
      close(fd);
      return 1;
    }
    off += n;
  }
  if (st.size != size) {
    printf("bigfile: FAIL size mismatch: expected %lu, actual %lu\n", size, st.size);
    close(fd);
    return 1;
  }
  if ((r = read(fd, &extra, 1)) != 0) {
    if (r < 0)
      printf("bigfile: FAIL read error at offset %lu\n", off);
    else
      printf("bigfile: FAIL data beyond stat size %lu\n", st.size);
    close(fd);
    return 1;
  }
  close(fd);
  printf("bigfile: OK %s matches size %lu seed %lu\n", path, size, seed);
  return 0;
}

static int
do_corrupt(char *path, uint64 off, int bit)
{
  unsigned char ob, nb;
  int fd;

  if ((fd = open(path, O_RDONLY)) < 0) {
    printf("bigfile: FAIL cannot open %s\n", path);
    return 1;
  }
  if (skip(fd, off) < 0 || read(fd, &ob, 1) != 1) {
    printf("bigfile: FAIL offset %lu is beyond end of %s\n", off, path);
    close(fd);
    return 1;
  }
  close(fd);
  nb = ob ^ (1 << bit);
  if ((fd = open(path, O_RDWR)) < 0) {
    printf("bigfile: FAIL cannot open %s for writing\n", path);
    return 1;
  }
  if (skip(fd, off) < 0 || write(fd, &nb, 1) != 1) {
    printf("bigfile: FAIL write error at offset %lu\n", off);
    close(fd);
    return 1;
  }
  close(fd);
  printf("bigfile: OK corrupted %s at offset %lu: 0x%x -> 0x%x\n", path, off, ob, nb);
  return 0;
}

static void
usage(void)
{
  fprintf(2, "usage: bigfile create <file> <size> <seed>\n"
             "       bigfile check <file> <size> <seed>\n"
             "       bigfile corrupt <file> <offset> <bit>\n");
  exit(2);
}

int
main(int argc, char *argv[])
{
  uint64 a, b;

  if (argc < 2)
    usage();
  if (strcmp(argv[1], "create") == 0 && argc == 5 &&
      parsenum(argv[3], &a) == 0 && parsenum(argv[4], &b) == 0)
    exit(do_create(argv[2], a, b));
  if (strcmp(argv[1], "check") == 0 && argc == 5 &&
      parsenum(argv[3], &a) == 0 && parsenum(argv[4], &b) == 0)
    exit(do_check(argv[2], a, b));
  if (strcmp(argv[1], "corrupt") == 0 && argc == 5 && parsenum(argv[3], &a) == 0 &&
      parsenum(argv[4], &b) == 0 && b < 8)
    exit(do_corrupt(argv[2], a, b));
  usage();
}
