#ifndef SO_LOADER_H
#define SO_LOADER_H

#include <stddef.h>
#include <stdint.h>

typedef void *(*so_sym_resolver_fn)(const char *name);

typedef struct {
    char *name;
    void *addr;
} SoSymbol;

typedef struct {
    void *base;
    size_t size;
    uintptr_t load_bias;

    const char *dynstr;
    const void *dynsym;
    uint32_t nsyms;
    const uint32_t *hash;
    const void *jmprel;
    size_t jmprel_count;

    void (*init_func)(void);
    void (**init_array)(void);
    size_t init_array_count;
} SoModule;

int so_load_from_memory(SoModule *mod, const void *elf_data, size_t elf_size,
                        so_sym_resolver_fn resolver);
void *so_find_symbol(const SoModule *mod, const char *name);
int so_hook_symbol(SoModule *mod, const char *name, void *replacement);
void so_unload(SoModule *mod);

#endif /* SO_LOADER_H */
