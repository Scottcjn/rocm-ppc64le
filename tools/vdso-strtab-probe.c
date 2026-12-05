#define _GNU_SOURCE
#include <link.h>
#include <stdio.h>
#include <string.h>
static int cb(struct dl_phdr_info* i, size_t s, void* d) {
  for (int k = 0; k < i->dlpi_phnum; k++) if (i->dlpi_phdr[k].p_type == PT_DYNAMIC) {
    ElfW(Dyn)* dyn = (ElfW(Dyn)*)(i->dlpi_addr + i->dlpi_phdr[k].p_vaddr);
    for (int j = 0; dyn[j].d_tag != DT_NULL; j++) if (dyn[j].d_tag == DT_STRTAB)
      printf("%-40s base=%#lx STRTAB d_ptr=%#lx %s\n", i->dlpi_name[0] ? i->dlpi_name : "(main)", (unsigned long)i->dlpi_addr,
             (unsigned long)dyn[j].d_un.d_ptr, dyn[j].d_un.d_ptr < i->dlpi_addr ? "<-- RELATIVE (not relocated)" : "");
  }
  return 0;
}
int main(void){ return dl_iterate_phdr(cb, 0); }
