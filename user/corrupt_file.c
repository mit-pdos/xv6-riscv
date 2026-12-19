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
    return;
  }

  if (fstat(file, &st) < 0) {
    printf("cannot get file info\n");
    close(file);
    return;
  }

  if (st.size <= offset) {
    printf("incorrect size of offset\n");
    close(file);
    return;
  }

  char byte;
  for (int i = 0; i <= offset; i++) {
    if (read(file, &byte, 1) != 1) {
      close(file);
      return;
    };
  }

  // change byte
  byte = ~byte;
  close(file);

  int wfile = open(filename, O_RDWR);
  if (wfile < 0) {
    printf("cannot open the file\n");
    return;
  }

  char skip;
  for (int i = 0; i < offset; i++) {
    if (read(wfile, &skip, 1) != 1) {
      close(wfile);
      return;
    };
  }
  if (write(wfile, &byte, 1) != 1) {
    printf("cannot write in file\n");
    return;
  }
  printf("successfully changed one byte\n");
  close(wfile);
}