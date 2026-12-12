#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  if(argc != 3){
    printf("usage: hexdump <n> <file>\n");
    exit(1);
  }

  int n = atoi(argv[1]);
  if(n <= 0 || n > 256)
    n = 256;

  int fd = open(argv[2], O_RDONLY);
  if(fd < 0){
    printf("open %s failed\n", argv[2]);
    exit(1);
  }

  char buf[256];
  int r = read(fd, buf, n);
  close(fd);

  if(r < 0){
    printf("Read error\n");
    exit(1);
  }
  if(r == 0){
    exit(0);
  }

  char hexchars[] = "0123456789abcdef";
  for(int i = 0; i < r; i++){
    unsigned char b = (unsigned char)buf[i];
    char hi = hexchars[(b >> 4) & 0xf];
    char lo = hexchars[b & 0xf];
    printf("%c%c ", hi, lo);
  }
  printf("\n");

  exit(0);
}
