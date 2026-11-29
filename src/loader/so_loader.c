#include "loader/so_loader.h"

#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define PAGE_SIZE_ARM 4096U
#define PAGE_START(x) ((x) & ~(PAGE_SIZE_ARM - 1U))
#define PAGE_END(x)   (((x) + PAGE_SIZE_ARM - 1U) & ~(PAGE_SIZE_ARM - 1U))

static int validate_elf_header(const Elf32_Ehdr *ehdr, size_t size) {
    if (size < sizeof(Elf32_Ehdr)) return -1;
    if (memcmp(ehdr->e_ident, ELFMAG, SELFMAG) != 0) return -1;
    if (ehdr->e_ident[EI_CLASS] != ELFCLASS32) return -1;
    if (ehdr->e_ident[EI_DATA] != ELFDATA2LSB) return -1;
    if (ehdr->e_type != ET_DYN) return -1;
    if (ehdr->e_machine != EM_ARM) return -1;
    return 0;
}

static void *lookup_internal_symbol(const SoModule *mod, const char *name) {
    if (!mod->dynsym || !mod->dynstr || mod->nsyms == 0) return NULL;
    const Elf32_Sym *syms = (const Elf32_Sym *)mod->dynsym;

    if (mod->hash) {
        uint32_t nbucket = mod->hash[0];
        const uint32_t *buckets = &mod->hash[2];
        const uint32_t *chains = &mod->hash[2 + nbucket];
        uint32_t h = 0;
        for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
            h = (h << 4) + *p;
            uint32_t g = h & 0xf0000000U;
            h ^= g >> 24;
            h &= ~g;
        }
        for (uint32_t i = buckets[h % nbucket]; i != 0 && i < mod->nsyms; i = chains[i]) {
            const Elf32_Sym *s = &syms[i];
            if (s->st_shndx != SHN_UNDEF && strcmp(mod->dynstr + s->st_name, name) == 0) {
                return (void *)(mod->load_bias + s->st_value);
            }
        }
        return NULL;
    }

    for (uint32_t i = 0; i < mod->nsyms; i++) {
        const Elf32_Sym *s = &syms[i];
        if (s->st_shndx != SHN_UNDEF && strcmp(mod->dynstr + s->st_name, name) == 0) {
            return (void *)(mod->load_bias + s->st_value);
        }
    }
    return NULL;
}

static int apply_relocations(SoModule *mod, const Elf32_Rel *rels, size_t count,
                             so_sym_resolver_fn resolver) {
    const Elf32_Sym *syms = (const Elf32_Sym *)mod->dynsym;
    for (size_t i = 0; i < count; i++) {
        uint32_t type = ELF32_R_TYPE(rels[i].r_info);
        uint32_t sym_idx = ELF32_R_SYM(rels[i].r_info);
        uint32_t *target = (uint32_t *)(mod->load_bias + rels[i].r_offset);

        switch (type) {
            case R_ARM_NONE:
                break;
            case R_ARM_RELATIVE:
                *target += (uint32_t)mod->load_bias;
                break;
            case R_ARM_ABS32:
            case R_ARM_GLOB_DAT:
            case R_ARM_JUMP_SLOT: {
                const Elf32_Sym *sym = &syms[sym_idx];
                const char *sname = mod->dynstr + sym->st_name;
                void *resolved = NULL;

                if (sym->st_shndx != SHN_UNDEF) {
                    resolved = (void *)(mod->load_bias + sym->st_value);
                } else {
                    if (resolver) resolved = resolver(sname);
                    if (!resolved) resolved = lookup_internal_symbol(mod, sname);
                }

                if (!resolved) {
                    fprintf(stderr, "[so_loader] ERROR: unresolved symbol '%s' (rel type %u)\n",
                            sname, type);
                    return -1;
                }

                if (type == R_ARM_ABS32) {
                    *target += (uint32_t)(uintptr_t)resolved;
                } else {
                    *target = (uint32_t)(uintptr_t)resolved;
                }
                break;
            }
            default:
                fprintf(stderr, "[so_loader] WARN: unhandled ARM relocation type %u\n", type);
                break;
        }
    }
    return 0;
}

int so_load_from_memory(SoModule *mod, const void *elf_data, size_t elf_size,
                        so_sym_resolver_fn resolver) {
    memset(mod, 0, sizeof(*mod));
    const uint8_t *raw = (const uint8_t *)elf_data;
    const Elf32_Ehdr *ehdr = (const Elf32_Ehdr *)raw;

    if (validate_elf_header(ehdr, elf_size) != 0) {
        fprintf(stderr, "[so_loader] Invalid ELF32 ARM shared object\n");
        return -1;
    }

    const Elf32_Phdr *phdrs = (const Elf32_Phdr *)(raw + ehdr->e_phoff);
    Elf32_Addr min_vaddr = UINT32_MAX;
    Elf32_Addr max_vaddr = 0;

    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdrs[i].p_type != PT_LOAD) continue;
        Elf32_Addr start = PAGE_START(phdrs[i].p_vaddr);
        Elf32_Addr end = PAGE_END(phdrs[i].p_vaddr + phdrs[i].p_memsz);
        if (start < min_vaddr) min_vaddr = start;
        if (end > max_vaddr) max_vaddr = end;
    }

    if (min_vaddr >= max_vaddr) {
        fprintf(stderr, "[so_loader] No PT_LOAD segments found\n");
        return -1;
    }

    size_t total_size = max_vaddr - min_vaddr;
    void *base = mmap(NULL, total_size, PROT_READ | PROT_WRITE | PROT_EXEC,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        perror("[so_loader] mmap");
        return -1;
    }

    mod->base = base;
    mod->size = total_size;
    mod->load_bias = (uintptr_t)base - min_vaddr;

    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdrs[i].p_type != PT_LOAD) continue;
        void *seg_dst = (void *)(mod->load_bias + phdrs[i].p_vaddr);
        if (phdrs[i].p_filesz > 0) {
            memcpy(seg_dst, raw + phdrs[i].p_offset, phdrs[i].p_filesz);
        }
        if (phdrs[i].p_memsz > phdrs[i].p_filesz) {
            memset((uint8_t *)seg_dst + phdrs[i].p_filesz, 0,
                   phdrs[i].p_memsz - phdrs[i].p_filesz);
        }
    }

    const Elf32_Dyn *dyn = NULL;
    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdrs[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf32_Dyn *)(mod->load_bias + phdrs[i].p_vaddr);
            break;
        }
    }

    if (!dyn) {
        fprintf(stderr, "[so_loader] No PT_DYNAMIC segment\n");
        so_unload(mod);
        return -1;
    }

    const Elf32_Rel *rel = NULL;
    size_t rel_sz = 0;
    const Elf32_Rel *jmprel = NULL;
    size_t jmprel_sz = 0;

    for (const Elf32_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
            case DT_STRTAB:
                mod->dynstr = (const char *)(mod->load_bias + d->d_un.d_ptr);
                break;
            case DT_SYMTAB:
                mod->dynsym = (const void *)(mod->load_bias + d->d_un.d_ptr);
                break;
            case DT_HASH:
                mod->hash = (const uint32_t *)(mod->load_bias + d->d_un.d_ptr);
                mod->nsyms = mod->hash[1];
                break;
            case DT_REL:
                rel = (const Elf32_Rel *)(mod->load_bias + d->d_un.d_ptr);
                break;
            case DT_RELSZ:
                rel_sz = d->d_un.d_val;
                break;
            case DT_JMPREL:
                jmprel = (const Elf32_Rel *)(mod->load_bias + d->d_un.d_ptr);
                break;
            case DT_PLTRELSZ:
                jmprel_sz = d->d_un.d_val;
                break;
            case DT_INIT:
                if (d->d_un.d_ptr) {
                    mod->init_func = (void (*)(void))(mod->load_bias + d->d_un.d_ptr);
                }
                break;
            case DT_INIT_ARRAY:
                mod->init_array = (void (**)(void))(mod->load_bias + d->d_un.d_ptr);
                break;
            case DT_INIT_ARRAYSZ:
                mod->init_array_count = d->d_un.d_val / sizeof(void *);
                break;
            default:
                break;
        }
    }

    if (mod->nsyms == 0 && ehdr->e_shoff != 0 && ehdr->e_shnum > 0 &&
        ehdr->e_shoff + (size_t)ehdr->e_shnum * ehdr->e_shentsize <= elf_size) {
        const Elf32_Shdr *shdrs = (const Elf32_Shdr *)(raw + ehdr->e_shoff);
        for (uint16_t i = 0; i < ehdr->e_shnum; i++) {
            if (shdrs[i].sh_type == SHT_DYNSYM && shdrs[i].sh_entsize > 0) {
                mod->nsyms = shdrs[i].sh_size / shdrs[i].sh_entsize;
                break;
            }
        }
    }

    if (rel && rel_sz > 0) {
        if (apply_relocations(mod, rel, rel_sz / sizeof(Elf32_Rel), resolver) != 0) {
            so_unload(mod);
            return -1;
        }
    }
    if (jmprel && jmprel_sz > 0) {
        mod->jmprel = jmprel;
        mod->jmprel_count = jmprel_sz / sizeof(Elf32_Rel);
        if (apply_relocations(mod, jmprel, mod->jmprel_count, resolver) != 0) {
            so_unload(mod);
            return -1;
        }
    }

    __builtin___clear_cache((char *)mod->base, (char *)mod->base + mod->size);

    if (mod->init_func) {
        mod->init_func();
    }
    if (mod->init_array) {
        for (size_t i = 0; i < mod->init_array_count; i++) {
            if (mod->init_array[i]) {
                mod->init_array[i]();
            }
        }
    }

    fprintf(stderr, "[so_loader] Loaded ELF at %p (%zu bytes, %u dynsyms)\n",
            mod->base, mod->size, mod->nsyms);
    return 0;
}

void *so_find_symbol(const SoModule *mod, const char *name) {
    return lookup_internal_symbol(mod, name);
}

int so_hook_symbol(SoModule *mod, const char *name, void *replacement) {
    if (!mod || !mod->jmprel || !mod->dynsym || !mod->dynstr || !name) return -1;
    const Elf32_Rel *rels = (const Elf32_Rel *)mod->jmprel;
    const Elf32_Sym *syms = (const Elf32_Sym *)mod->dynsym;
    int patched = 0;
    for (size_t i = 0; i < mod->jmprel_count; i++) {
        uint32_t sym_idx = ELF32_R_SYM(rels[i].r_info);
        const char *sname = mod->dynstr + syms[sym_idx].st_name;
        if (strcmp(sname, name) == 0) {
            uint32_t *target = (uint32_t *)(mod->load_bias + rels[i].r_offset);
            *target = (uint32_t)(uintptr_t)replacement;
            patched++;
        }
    }
    return patched > 0 ? 0 : -1;
}

void so_unload(SoModule *mod) {
    if (mod->base && mod->base != MAP_FAILED && mod->size > 0) {
        munmap(mod->base, mod->size);
    }
    memset(mod, 0, sizeof(*mod));
}
