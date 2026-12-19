#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"
#include "kernel/stat.h"

void
main(int argc, char **argv)
{
  if (argc != 3) {
    printf("usage: corrupt_file [filename] [offset]\n");
    exit(1);
  }

  char *filename = argv[1];
  uint64 offset = atoi(argv[2]);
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

  char byte;
  for (int i = 0; i <= offset; i++) {
    if (read(file, &byte, 1) != 1) {
      close(file);
      exit(1);
    };
  }

  // change byte
  byte = ~byte;
  close(file);

  int wfile = open(filename, O_RDWR);
  if (wfile < 0) {
    printf("cannot open the file\n");
    exit(1);
  }

  char skip;
  for (int i = 0; i < offset; i++) {
    if (read(wfile, &skip, 1) != 1) {
      close(wfile);
      printf("cannot read the file\n");
      exit(1);
    };
  }
  if (write(wfile, &byte, 1) != 1) {
    printf("cannot write in file\n");
    exit(1);
  }
  printf("successfully changed one byte\n");
  close(wfile);
  exit(0);
}