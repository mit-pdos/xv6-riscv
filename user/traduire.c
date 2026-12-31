#include "kernel/types.h"
#include "kernel/riscv.h"
#include "kernel/memlayout.h"
#include "user/user.h"

// Une adresse sur 64 bits contient au plus 16 chiffres hexadécimaux.
static int
parse_address(const char *s, uint64 *va)
{
  if (s[0] != '0' || (s[1] != 'x' && s[1] != 'X'))
    return -1;
  s += 2;
  if (*s == 0 || strlen(s) > 16)
    return -1;

  uint64 value = 0;
  for (; *s; s++) {
    int digit;
    if (*s >= '0' && *s <= '9')
      digit = *s - '0';
    else if (*s >= 'a' && *s <= 'f')
      digit = *s - 'a' + 10;
    else if (*s >= 'A' && *s <= 'F')
      digit = *s - 'A' + 10;
    else
      return -1;
    value = value * 16 + digit;
  }
  *va = value;
  return 0;
}

static void
print_translation(uint64 va, uint64 pa)
{
  if (pa == TRADUIRE_ERROR)
    printf("0x%lx -> adresse invalide\n", va);
  else
    printf("0x%lx -> 0x%lx (valide)\n", va, pa);
}

static int
check(const char *label, uint64 va, uint64 pa, int ok)
{
  printf("[%s] %s  ", ok ? "OK" : "ECHEC", label);
  print_translation(va, pa);
  return ok;
}

static int
run_tests(void)
{
  char *page = sbrk(PGSIZE);
  if (page == SBRK_ERROR) {
    fprintf(2, "[ECHEC] Allocation de la page impossible\n");
    return 1;
  }

  uint64 va = (uint64)page;
  uint64 base = traduire(page);
  int base_ok = base >= KERNBASE && base < PHYSTOP && base % PGSIZE == 0;
  int passed = check("Page allouee", va, base, base_ok);

  // Dans une même page, le décalage en octets est conservé.
  const int offset = 42;
  uint64 pa = traduire(page + offset);
  passed += check("Decalage +42", va + offset, pa,
                  base_ok && pa == base + offset);

  if (sbrk(-PGSIZE) == SBRK_ERROR) {
    fprintf(2, "[ECHEC] Liberation de la page impossible\n");
    return 1;
  }
  // Interroger la table des pages sans lire la mémoire libérée.
  pa = traduire((void *)va);
  passed += check("Page liberee", va, pa, pa == TRADUIRE_ERROR);

  printf("%d/3 tests reussis\n", passed);
  return passed != 3;
}

int
main(int argc, char *argv[])
{
  if (argc == 1)
    return run_tests();

  uint64 va;
  if (argc != 2 || parse_address(argv[1], &va) < 0) {
    fprintf(2, "Format incorrect. Essayez traduire 0x2A "
               "(1 a 16 chiffres hexadecimaux).\n");
    return 1;
  }

  uint64 pa = traduire((void *)va);
  print_translation(va, pa);
  return pa == TRADUIRE_ERROR;
}
