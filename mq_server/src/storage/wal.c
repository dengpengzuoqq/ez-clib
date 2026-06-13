#include "storage/wal.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// WAL 文件格式：每条记录固定 40 字节 (timestamp:8 + sequence:8 + offset:8 + symbol:16)
#define WAL_ENTRY_SIZE (sizeof(int64_t) * 3 + 16)

struct wal_s {
    FILE* fp;
    char path[512];
};

wal_t* wal_open(const char* path) {
    wal_t* wal = ez_calloc(1, sizeof(wal_t));
    if (!wal) return NULL;
    strncpy(wal->path, path, sizeof(wal->path) - 1);
    wal->fp = fopen(path, "a+b");
    if (!wal->fp) {
        ez_free(wal);
        return NULL;
    }
    return wal;
}

int wal_append(wal_t* wal, const wal_entry_t* entry) {
    if (!wal || !wal->fp) return -1;
    size_t n = fwrite(entry, WAL_ENTRY_SIZE, 1, wal->fp);
    if (n != 1) return -1;
    fflush(wal->fp);
    fsync(fileno(wal->fp));
    return 0;
}

int wal_replay(wal_t* wal, wal_entry_t* entries, int max_entries) {
    if (!wal || !wal->fp) return -1;

    fseek(wal->fp, 0, SEEK_SET);
    int count = 0;
    wal_entry_t entry;
    while (count < max_entries) {
        size_t n = fread(&entry, WAL_ENTRY_SIZE, 1, wal->fp);
        if (n != 1) break;
        entries[count++] = entry;
    }
    return count;
}

int wal_truncate(wal_t* wal) {
    if (!wal || !wal->fp) return -1;
    // close and reopen with truncation
    fclose(wal->fp);
    wal->fp = fopen(wal->path, "wb");
    if (!wal->fp) return -1;
    return 0;
}

void wal_close(wal_t* wal) {
    if (!wal) return;
    if (wal->fp) fclose(wal->fp);
    ez_free(wal);
}
