#include "apk/apk_reader.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int cmp_entry(const void *a, const void *b) {
    const ApkEntry *ea = (const ApkEntry *)a;
    const ApkEntry *eb = (const ApkEntry *)b;
    return strcmp(ea->name, eb->name);
}

static int cmp_key_entry(const void *key, const void *elem) {
    const char *name = (const char *)key;
    const ApkEntry *e = (const ApkEntry *)elem;
    return strcmp(name, e->name);
}

int apk_open(ApkArchive *apk, const char *path) {
    memset(apk, 0, sizeof(*apk));
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror("[apk_reader] fopen");
        return -1;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    long file_size = ftell(fp);
    if (file_size < 22) {
        fclose(fp);
        return -1;
    }

    long search_len = file_size < 65557L ? file_size : 65557L;
    long search_start = file_size - search_len;
    uint8_t *tail = (uint8_t *)malloc((size_t)search_len);
    if (!tail) {
        fclose(fp);
        return -1;
    }

    fseek(fp, search_start, SEEK_SET);
    if (fread(tail, 1, (size_t)search_len, fp) != (size_t)search_len) {
        free(tail);
        fclose(fp);
        return -1;
    }

    long eocd_off = -1;
    for (long i = search_len - 22; i >= 0; i--) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4b &&
            tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            eocd_off = i;
            break;
        }
    }

    if (eocd_off < 0) {
        fprintf(stderr, "[apk_reader] EOCD not found\n");
        free(tail);
        fclose(fp);
        return -1;
    }

    uint16_t total_entries = rd16(tail + eocd_off + 10);
    uint32_t cd_size = rd32(tail + eocd_off + 12);
    uint32_t cd_off = rd32(tail + eocd_off + 16);
    free(tail);

    uint8_t *cd = (uint8_t *)malloc(cd_size);
    if (!cd) {
        fclose(fp);
        return -1;
    }

    fseek(fp, (long)cd_off, SEEK_SET);
    if (fread(cd, 1, cd_size, fp) != cd_size) {
        free(cd);
        fclose(fp);
        return -1;
    }

    ApkEntry *entries = (ApkEntry *)calloc(total_entries, sizeof(ApkEntry));
    if (!entries) {
        free(cd);
        fclose(fp);
        return -1;
    }

    size_t pos = 0;
    size_t idx = 0;
    while (pos + 46 <= cd_size && idx < total_entries) {
        if (rd32(cd + pos) != 0x02014b50U) break;
        uint16_t method = rd16(cd + pos + 10);
        uint32_t comp_size = rd32(cd + pos + 20);
        uint32_t uncomp_size = rd32(cd + pos + 24);
        uint16_t name_len = rd16(cd + pos + 28);
        uint16_t extra_len = rd16(cd + pos + 30);
        uint16_t comment_len = rd16(cd + pos + 32);
        uint32_t local_off = rd32(cd + pos + 42);

        if (pos + 46 + name_len > cd_size) break;

        char *name = (char *)malloc((size_t)name_len + 1);
        memcpy(name, cd + pos + 46, name_len);
        name[name_len] = '\0';

        entries[idx].name = name;
        entries[idx].method = method;
        entries[idx].comp_size = comp_size;
        entries[idx].uncomp_size = uncomp_size;
        entries[idx].local_header_off = local_off;
        idx++;

        pos += 46 + name_len + extra_len + comment_len;
    }

    free(cd);
    qsort(entries, idx, sizeof(ApkEntry), cmp_entry);

    apk->fp = fp;
    apk->entries = entries;
    apk->count = idx;
    fprintf(stderr, "[apk_reader] Indexed %zu entries from %s\n", apk->count, path);
    return 0;
}

int apk_preload_ram(ApkArchive *apk) {
    if (!apk || !apk->fp || apk->ram_buf) return 0;
    if (fseek(apk->fp, 0, SEEK_END) != 0) return -1;
    long sz = ftell(apk->fp);
    if (sz <= 0) return -1;
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) return -1;
    fseek(apk->fp, 0, SEEK_SET);
    if (fread(buf, 1, (size_t)sz, apk->fp) != (size_t)sz) {
        free(buf);
        return -1;
    }
    apk->ram_buf = buf;
    apk->ram_size = (size_t)sz;
    fprintf(stderr, "[apk_reader] Preloaded %.2f MB into RAM\n", (double)sz / (1024.0 * 1024.0));
    return 0;
}

void apk_close(ApkArchive *apk) {
    if (apk->ram_buf) {
        free(apk->ram_buf);
    }
    if (apk->entries) {
        for (size_t i = 0; i < apk->count; i++) {
            free(apk->entries[i].name);
        }
        free(apk->entries);
    }
    if (apk->fp) {
        fclose(apk->fp);
    }
    memset(apk, 0, sizeof(*apk));
}

static const ApkEntry *find_entry(const ApkArchive *apk, const char *name) {
    if (!apk->entries || !name) return NULL;
    return (const ApkEntry *)bsearch(name, apk->entries, apk->count,
                                     sizeof(ApkEntry), cmp_key_entry);
}

int apk_exists(const ApkArchive *apk, const char *name) {
    return find_entry(apk, name) != NULL;
}

size_t apk_file_size(const ApkArchive *apk, const char *name) {
    const ApkEntry *e = find_entry(apk, name);
    return e ? (size_t)e->uncomp_size : 0;
}

int apk_read_file(const ApkArchive *apk, const char *name, void **out_buf, size_t *out_size) {
    const ApkEntry *e = find_entry(apk, name);
    if (!e) return -1;

    if (apk->ram_buf && (size_t)e->local_header_off + 30 <= apk->ram_size) {
        const uint8_t *lfh = apk->ram_buf + e->local_header_off;
        if (rd32(lfh) != 0x04034b50U) return -1;
        uint16_t name_len = rd16(lfh + 26);
        uint16_t extra_len = rd16(lfh + 28);
        size_t data_off = (size_t)e->local_header_off + 30 + name_len + extra_len;
        if (data_off + e->comp_size > apk->ram_size) return -1;
        const uint8_t *src = apk->ram_buf + data_off;

        if (e->method == 0) {
            uint8_t *buf = (uint8_t *)malloc(e->uncomp_size + 1);
            if (!buf) return -1;
            if (e->uncomp_size > 0) memcpy(buf, src, e->uncomp_size);
            buf[e->uncomp_size] = '\0';
            *out_buf = buf;
            *out_size = e->uncomp_size;
            return 0;
        }
        if (e->method == 8) {
            uint8_t *uncomp = (uint8_t *)malloc(e->uncomp_size + 1);
            if (!uncomp) return -1;
            z_stream zs;
            memset(&zs, 0, sizeof(zs));
            zs.next_in = (Bytef *)src;
            zs.avail_in = e->comp_size;
            zs.next_out = uncomp;
            zs.avail_out = e->uncomp_size;
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
                free(uncomp);
                return -1;
            }
            int zrc = inflate(&zs, Z_FINISH);
            inflateEnd(&zs);
            if (zrc != Z_STREAM_END && zrc != Z_OK) {
                free(uncomp);
                return -1;
            }
            uncomp[e->uncomp_size] = '\0';
            *out_buf = uncomp;
            *out_size = e->uncomp_size;
            return 0;
        }
    }

    uint8_t lfh[30];
    fseek(apk->fp, (long)e->local_header_off, SEEK_SET);
    if (fread(lfh, 1, 30, apk->fp) != 30 || rd32(lfh) != 0x04034b50U) {
        return -1;
    }
    uint16_t name_len = rd16(lfh + 26);
    uint16_t extra_len = rd16(lfh + 28);
    long data_off = (long)e->local_header_off + 30 + name_len + extra_len;

    fseek(apk->fp, data_off, SEEK_SET);

    if (e->method == 0) {
        uint8_t *buf = (uint8_t *)malloc(e->uncomp_size + 1);
        if (!buf) return -1;
        if (e->uncomp_size > 0 && fread(buf, 1, e->uncomp_size, apk->fp) != e->uncomp_size) {
            free(buf);
            return -1;
        }
        buf[e->uncomp_size] = '\0';
        *out_buf = buf;
        *out_size = e->uncomp_size;
        return 0;
    }

    if (e->method == 8) {
        uint8_t *comp = (uint8_t *)malloc(e->comp_size);
        uint8_t *uncomp = (uint8_t *)malloc(e->uncomp_size + 1);
        if (!comp || !uncomp) {
            free(comp);
            free(uncomp);
            return -1;
        }
        if (fread(comp, 1, e->comp_size, apk->fp) != e->comp_size) {
            free(comp);
            free(uncomp);
            return -1;
        }

        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        zs.next_in = comp;
        zs.avail_in = e->comp_size;
        zs.next_out = uncomp;
        zs.avail_out = e->uncomp_size;

        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            free(comp);
            free(uncomp);
            return -1;
        }
        int zrc = inflate(&zs, Z_FINISH);
        inflateEnd(&zs);
        free(comp);

        if (zrc != Z_STREAM_END && zrc != Z_OK) {
            free(uncomp);
            return -1;
        }
        uncomp[e->uncomp_size] = '\0';
        *out_buf = uncomp;
        *out_size = e->uncomp_size;
        return 0;
    }

    fprintf(stderr, "[apk_reader] Unsupported compression method %u for %s\n", e->method, name);
    return -1;
}
