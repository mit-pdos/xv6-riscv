#include "types.h"
#include "riscv.h"
#include "defs.h"

static void
print_entries(pagetable_t pagetable, int depth)
{
  static char *indent[] = {"", "......... ", "..................."};
  static char hex[] = "0123456789abcdef";

  for (int i = 0; i < 512; i++) {
    pte_t pte = pagetable[i];
    if ((pte & PTE_V) == 0)
      continue;

    uint64 pa = PTE2PA(pte);
    printk("%s0x%c%c%c -> %p %c%c%c%c%c%c%c\n", indent[depth],
           hex[(i >> 8) & 0xf], hex[(i >> 4) & 0xf], hex[i & 0xf], (void *)pa,
           (pte & PTE_R) ? 'R' : '_', (pte & PTE_W) ? 'W' : '_',
           (pte & PTE_X) ? 'X' : '_', (pte & PTE_U) ? 'U' : '_',
           (pte & PTE_G) ? 'G' : '_', (pte & PTE_A) ? 'A' : '_',
           (pte & PTE_D) ? 'D' : '_');

    if (depth < 2 && (pte & (PTE_R | PTE_W | PTE_X)) == 0)
      print_entries((pagetable_t)pa, depth + 1);
  }
}

void
ppage_info(pagetable_t pagetable)
{
  printk("PAGETABLE %p\n", (void *)pagetable);
  print_entries(pagetable, 0);
}
