#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

#define MODE_CREATE  0
#define MODE_CHECK   1
#define MODE_CORRUPT 2

#define LCG_MULTIPLIER 6364136223846793005ULL
#define LCG_INCREMENT  1442695040888963407ULL
#define CHUNK_SIZE     4096

struct lcg_state {
  uint64 state;
};

static uint64
parse_uint64(const char *str)
{
  uint64 result = 0;

  while (*str == ' ' || *str == '\t') {
    str++;
  }
  while (*str >= '0' && *str <= '9') {
    result = result * 10 + (*str - '0');
    str++;
  }
  return result;
}

static void
print_uint64(uint64 value)
{
  char digits_buffer[20];
  int digits_count = 0;

  if (value == 0) {
    printf("0");
    return;
  }

  while (value > 0) {
    digits_buffer[digits_count++] = '0' + (value % 10);
    value /= 10;
  }

  for (int i = digits_count - 1; i >= 0; i--) {
    printf("%c", digits_buffer[i]);
  }
}

static void
print_hex64(uint64 value)
{
  char hex_buffer[16];
  int hex_count = 0;
  const char hex_chars[] = "0123456789abcdef";

  if (value == 0) {
    printf("0x0");
    return;
  }

  while (value > 0) {
    hex_buffer[hex_count++] = hex_chars[value & 0xF];
    value >>= 4;
  }

  printf("0x");
  for (int i = hex_count - 1; i >= 0; i--) {
    printf("%c", hex_buffer[i]);
  }
}

static void
lcg_init(struct lcg_state *lcg, uint64 seed)
{
  lcg->state = seed;
}

static uint64
lcg_next(struct lcg_state *lcg)
{
  lcg->state = lcg->state * LCG_MULTIPLIER + LCG_INCREMENT;
  return lcg->state;
}

static void
fill_buffer(struct lcg_state *lcg, char *buffer, uint64 size)
{
  uint64 bytes_filled = 0;

  while (bytes_filled < size) {
    uint64 random_value = lcg_next(lcg);

    for (int i = 0; i < sizeof(random_value) && bytes_filled < size; i++) {
      buffer[bytes_filled++] = (char)(random_value & 0xFF);
      random_value >>= 8;
    }
  }
}

static int
create_file(const char *filename, uint64 size, uint64 seed)
{
  int fd = open(filename, O_CREATE | O_WRONLY | O_TRUNC);
  if (fd < 0) {
    fprintf(2, "Error: Unable to create file %s\n", filename);
    return -1;
  }

  struct lcg_state lcg;
  lcg_init(&lcg, seed);

  static char buffer[CHUNK_SIZE];
  uint64 bytes_written = 0;

  while (bytes_written < size) {
    uint64 remaining_bytes = size - bytes_written;
    uint64 chunk_size =
      (remaining_bytes > CHUNK_SIZE) ? CHUNK_SIZE : remaining_bytes;

    fill_buffer(&lcg, buffer, chunk_size);

    int written = write(fd, buffer, (uint)chunk_size);
    if (written != (int)chunk_size) {
      fprintf(2, "bigtest: write error in '%s' at offset ", filename);
      print_uint64(bytes_written);
      fprintf(2, " (wrote %d bytes, expected ", written);
      print_uint64(chunk_size);
      fprintf(2, ")\n");
      close(fd);
      return -1;
    }
    bytes_written += written;
  }

  close(fd);
  printf("bigtest: created file '%s' of size ", filename);
  print_uint64(bytes_written);
  printf(" bytes with seed ");
  print_uint64(seed);
  printf("\n");

  return 0;
}

static int
check_file(const char *filename, uint64 size, uint64 seed)
{
  int fd = open(filename, O_RDONLY);
  if (fd < 0) {
    fprintf(2, "Error: Unable to open file %s for reading\n", filename);
    return -1;
  }

  struct lcg_state lcg;
  lcg_init(&lcg, seed);

  struct stat st;
  if (fstat(fd, &st) < 0) {
    fprintf(2, "Error: Unable to stat file %s\n", filename);
    close(fd);
    return -1;
  }

  if ((uint64)st.size != size) {
    fprintf(2, "Error: File size mismatch for %s (expected ", filename);
    print_uint64(size);
    fprintf(2, ", got ");
    print_uint64((uint64)st.size);
    fprintf(2, ")\n");
    close(fd);
    return -1;
  }

  static char read_buffer[CHUNK_SIZE];
  static char expected_buffer[CHUNK_SIZE];
  uint64 current_offset = 0;

  while (current_offset < size) {
    uint64 remaining_bytes = size - current_offset;
    uint64 chunk_size =
      (remaining_bytes > CHUNK_SIZE) ? CHUNK_SIZE : remaining_bytes;

    int read_bytes = read(fd, read_buffer, (uint)chunk_size);
    if (read_bytes != (int)chunk_size) {
      fprintf(2, "bigtest: read error in '%s' at offset ", filename);
      print_uint64(current_offset);
      fprintf(2, " (read %d bytes, expected ", read_bytes);
      print_uint64(chunk_size);
      fprintf(2, ")\n");
      close(fd);
      return -1;
    }

    fill_buffer(&lcg, expected_buffer, chunk_size);

    for (uint64 i = 0; i < (int)chunk_size; i++) {
      if (read_buffer[i] != expected_buffer[i]) {
        fprintf(2, "bigtest: data mismatch in '%s' at offset ", filename);
        print_uint64(current_offset + i);
        fprintf(2, " expected ");
        print_hex64((uint64)expected_buffer[i]);
        fprintf(2, " got ");
        print_hex64((uint64)read_buffer[i]);
        fprintf(2, "\n");
        close(fd);
        return -1;
      }
    }

    current_offset += chunk_size;
  }

  close(fd);
  printf("bigtest: verified file '%s' of size ", filename);
  print_uint64(size);
  printf(" bytes with seed ");
  print_uint64(seed);
  printf("\n");

  return 0;
}

static int
corrupt_file(const char *filename, uint64 offset, int byte_value)
{
  int fd = open(filename, O_RDWR);
  if (fd < 0) {
    fprintf(2, "Error: Unable to open file %s for reading and writing\n",
            filename);
    return -1;
  }

  struct stat st;
  if (fstat(fd, &st) < 0) {
    fprintf(2, "Error: Unable to stat file %s\n", filename);
    close(fd);
    return -1;
  }

  if (offset >= (uint64)st.size) {
    fprintf(2, "Error: Offset exceeds file size for %s\n", filename);
    close(fd);
    return -1;
  }

  char buffer[CHUNK_SIZE];
  uint64 bytes_to_skip = offset;
  while (bytes_to_skip > 0) {
    uint64 chunk = bytes_to_skip;
    if (chunk > CHUNK_SIZE)
      chunk = CHUNK_SIZE;

    int n = read(fd, buffer, (uint)chunk);
    if (n != (int)chunk) {
      fprintf(2, "Error: Read failed at offset ");
      print_uint64(offset - bytes_to_skip);
      fprintf(2, "\n");
      close(fd);
      return -1;
    }
    bytes_to_skip -= n;
  }

  char byte;
  if (read(fd, &byte, 1) != 1) {
    fprintf(2, "Error: Read failed at offset ");
    print_uint64(offset);
    fprintf(2, "\n");
    close(fd);
    return -1;
  }

  int xor_mask = byte_value & 0xFF;
  if (xor_mask == 0) {
    xor_mask = 1;
  }
  byte ^= (char)xor_mask;

  if (write(fd, &byte, 1) != 1) {
    fprintf(2, "Error: Write failed at offset ");
    print_uint64(offset);
    fprintf(2, "\n");
    close(fd);
    return -1;
  }

  close(fd);

  printf("bigtest: corrupted file '%s' at offset ", filename);
  print_uint64(offset);
  printf(" using XOR mask ");
  print_hex64((uint64)xor_mask);
  printf("\n");

  return 0;
}

int
main(int argc, char *argv[])
{
  if (argc < 2) {
    fprintf(2, "Usage:\n");
    fprintf(2, "bigtest create <filename> <size> <seed>\n");
    fprintf(2, "bigtest check <filename> <size> <seed>\n");
    fprintf(2, "bigtest corrupt <filename> <offset> <byte_value>\n");
    exit(1);
  }

  const char *mode_str = argv[1];
  int mode;

  if (strcmp(mode_str, "create") == 0) {
    mode = MODE_CREATE;
  } else if (strcmp(mode_str, "check") == 0) {
    mode = MODE_CHECK;
  } else if (strcmp(mode_str, "corrupt") == 0) {
    mode = MODE_CORRUPT;
  } else {
    fprintf(2, "Error: Unknown mode '%s'\n", mode_str);
    exit(1);
  }

  switch (mode) {
  case MODE_CREATE:
    if (argc != 5) {
      fprintf(2, "Usage: bigtest create <filename> <size> <seed>\n");
      exit(1);
    }
    exit(create_file(argv[2], parse_uint64(argv[3]), parse_uint64(argv[4])));
  case MODE_CHECK:
    if (argc != 5) {
      fprintf(2, "Usage: bigtest check <filename> <size> <seed>\n");
      exit(1);
    }
    exit(check_file(argv[2], parse_uint64(argv[3]), parse_uint64(argv[4])));
  case MODE_CORRUPT:
    if (argc != 5) {
      fprintf(2, "Usage: bigtest corrupt <filename> <offset> <byte_value>\n");
      exit(1);
    }
    exit(
      corrupt_file(argv[2], parse_uint64(argv[3]), (int)parse_uint64(argv[4])));
  }
  exit(0);
}
