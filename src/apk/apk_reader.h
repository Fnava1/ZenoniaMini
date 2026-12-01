#ifndef APK_READER_H
#define APK_READER_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    char *name;
    uint16_t method;
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t local_header_off;
} ApkEntry;

typedef struct {
    FILE *fp;
    ApkEntry *entries;
    size_t count;
    uint8_t *ram_buf;
    size_t ram_size;
} ApkArchive;

int apk_open(ApkArchive *apk, const char *path);
int apk_preload_ram(ApkArchive *apk);
void apk_close(ApkArchive *apk);
int apk_exists(const ApkArchive *apk, const char *name);
size_t apk_file_size(const ApkArchive *apk, const char *name);
int apk_read_file(const ApkArchive *apk, const char *name, void **out_buf, size_t *out_size);

#endif /* APK_READER_H */
