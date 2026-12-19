#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"
#include "kernel/stat.h"

#define FACTOR     6364136223846793005
#define INCREMENT  1442695040888963407
#define CHUNK_SIZE 4096

static uint64 item;

uint64
next_item()
{
  item = FACTOR * item + INCREMENT;
  return item;
}

void
main(int argc, char **argv)
{
  if (argc != 4) {
    printf("usage: corrupt_file [filename] [offset] [seed]\n");
    exit(1);
  }

  char *filename = argv[1];
  uint64 offset = atoi(argv[2]);
  uint64 seed = atoi(argv[3]);
  item = seed;
  struct stat st;

  int file = open(filename, O_RDWR);
  if (file < 0) {
    printf("cannot open the file\n");
    exit(1);
  }

  if (fstat(file, &st) < 0) {
    printf("cannot get file info\n");
    close(file);
    exit(1);
  }

  if (st.size <= offset) {
    printf("incorrect size of offset\n");
    close(file);
    exit(1);
  }

  uint64 item_index = offset / sizeof(uint64);
  uint64 generated = 0;

  for (uint64 i = 0; i <= item_index; i++) {
    generated = next_item();
  }

  uint64 needed_byte_index = offset % sizeof(uint64);
  char expected = (generated >> (needed_byte_index * 8)) & 0xFF;
  char corrupted = expected ^ 0xFF;

  uint64 remaining = offset;
  char *buffer = malloc(CHUNK_SIZE);
  while (remaining > 0) {
    int chunk;
    if (remaining > CHUNK_SIZE)
      chunk = CHUNK_SIZE;
    else
      chunk = remaining;
    int n = read(file, buffer, chunk);
    if (n != chunk) {
      printf("cannot reach offset\n");
      close(file);
      exit(1);
    }
    remaining -= n;
  }

  while (write(file, &corrupted, 1) != 1) {
  }
  printf("successfully changed one byte\n");
  close(file);
  exit(0);
}