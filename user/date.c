#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static void
print_padded(uint64 v, int width)
{
  char buf[20];
  if(width > (int)sizeof(buf))
    width = sizeof(buf);
  for(int i = width - 1; i >= 0; i--){
    buf[i] = '0' + (v % 10);
    v /= 10;
  }
  for(int i = 0; i < width; i++)
    printf("%c", buf[i]);
}

int
main(void)
{
  int fd = open("rtc", O_RDONLY);
  if(fd < 0){
    printf("cannot open rtc\n");
    exit(1);
  }

  uint64 t;
  if(read(fd, &t, sizeof(t)) != sizeof(t)){
    printf("read error\n");
    close(fd);
    exit(1);
  }
  close(fd);

  uint64 sec  = t / 1000000000ULL;
  uint64 nsec = t % 1000000000ULL;

  uint64 days = sec / 86400;
  uint64 rem  = sec % 86400;

  int hour = rem / 3600;
  int min  = (rem % 3600) / 60;
  int s    = rem % 60;

  int year = 1970;
  while(1){
    int ydays = 365;
    if((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)
      ydays = 366;
    if(days < (uint64)ydays)
      break;
    days -= ydays;
    year++;
  }

  int mdays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)
    mdays[1] = 29;

  int month = 0;
  while(days >= (uint64)mdays[month]){
    days -= mdays[month];
    month++;
  }

  print_padded(days + 1, 2);      printf(".");
  print_padded(month + 1, 2);     printf(".");
  print_padded(year, 4);          printf(" ");
  print_padded(hour, 2);          printf(":");
  print_padded(min, 2);           printf(":");
  print_padded(s, 2);             printf(".");
  print_padded(nsec, 9);          printf("\n");

  exit(0);
}
