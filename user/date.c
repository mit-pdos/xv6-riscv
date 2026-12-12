#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static int
leapyear(uint64 year)
{
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

// xv6 printf has no field widths, so write each zero-padded field here.
static void
decimal(char *dst, uint64 value, int width)
{
  while (width > 0) {
    dst[--width] = '0' + value % 10;
    value /= 10;
  }
}

static void
printdate(uint64 ns)
{
  static const int monthdays[] = {
    31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
  };
  uint64 seconds = ns / 1000000000ULL;
  uint64 days = seconds / 86400;
  uint64 year = 1970;
  int month = 0;
  char out[] = "00.00.0000 00:00:00.000000000\n";

  while (days >= 365 + leapyear(year)) {
    days -= 365 + leapyear(year);
    year++;
  }
  for (;;) {
    int count = monthdays[month] + (month == 1 && leapyear(year));
    if (days < count)
      break;
    days -= count;
    month++;
  }

  decimal(out, days + 1, 2);
  decimal(out + 3, month + 1, 2);
  decimal(out + 6, year, 4);
  decimal(out + 11, seconds / 3600 % 24, 2);
  decimal(out + 14, seconds / 60 % 60, 2);
  decimal(out + 17, seconds % 60, 2);
  decimal(out + 20, ns % 1000000000ULL, 9);
  printf("%s", out);
}

int
main(void)
{
  int fd = open("rtc", O_RDONLY);
  uint64 ns;

  if (fd < 0) {
    fprintf(2, "date: cannot open rtc\n");
    exit(1);
  }
  int n = read(fd, &ns, sizeof(ns));
  close(fd);
  if (n != sizeof(ns)) {
    fprintf(2, "date: expected 8 bytes from rtc, got %d\n", n);
    exit(1);
  }

  // Interpret the RTC epoch directly; the guest has no timezone database.
  printdate(ns);
  exit(0);
}
