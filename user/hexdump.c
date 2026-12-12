#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static int
parse_count(const char *text, int *count)
{
  int value = 0;

  if (*text == 0)
    return -1;
  for (; *text; text++) {
    if (*text < '0' || *text > '9')
      return -1;
    int digit = *text - '0';
    if (value > (0x7fffffff - digit) / 10)
      return -1;
    value = value * 10 + digit;
  }
  *count = value;
  return 0;
}

int
main(int argc, char **argv)
{
  static const char digits[] = "0123456789abcdef";
  uchar buf[512];
  char output[3 * sizeof(buf)];
  int remaining, printed = 0;

  if (argc != 3 || parse_count(argv[1], &remaining) < 0) {
    fprintf(2, "Usage: hexdump count path\n");
    exit(1);
  }

  int fd = open(argv[2], O_RDONLY);
  if (fd < 0) {
    fprintf(2, "Cannot open %s\n", argv[2]);
    exit(1);
  }

  while (remaining > 0) {
    int wanted = remaining;
    if (wanted > (int)sizeof(buf))
      wanted = sizeof(buf);
    int n = read(fd, buf, wanted);
    if (n < 0 || n > wanted) {
      if (printed)
        printf("\n");
      fprintf(2, "Read error\n");
      close(fd);
      exit(1);
    }
    if (n == 0)
      break;

    int length = 0;
    for (int i = 0; i < n; i++) {
      if (printed)
        output[length++] = ' ';
      output[length++] = digits[buf[i] >> 4];
      output[length++] = digits[buf[i] & 15];
      printed = 1;
    }
    if (write(1, output, length) != length) {
      fprintf(2, "Write error\n");
      close(fd);
      exit(1);
    }
    remaining -= n;
  }

  if (printed && write(1, "\n", 1) != 1) {
    fprintf(2, "Write error\n");
    close(fd);
    exit(1);
  }
  close(fd);
  exit(0);
}
