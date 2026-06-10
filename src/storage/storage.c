#include "storage/storage.h"
#include "ez_malloc.h"
#include "ez_util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct storage_s {
    FILE* fp;
    char path[512];
    int64_t offset;        // 当前写入偏移
    int64_t last_ts;       // 上一次写入的时间戳
    int64_t last_seq;      // 上一次写入的序列号
};

storage_t* storage_open(const char* path) {
    storage_t* store = ez_calloc(1, sizeof(storage_t));
    if (!store) return NULL;
    strncpy(store->path, path, sizeof(store->path) - 1);
    store->fp = fopen(path, "a+b");
    if (!store->fp) {
        ez_free(store);
        return NULL;
    }
    // seek to end to get current offset
    fseek(store->fp, 0, SEEK_END);
    store->offset = (int64_t)ftell(store->fp);
    return store;
}

int storage_append(storage_t* store, const uint8_t* data, size_t len,
                   msg_id_t* id, int64_t* offset) {
    if (!store || !store->fp) return -1;

    // assign msg_id using microsecond timestamp (consistent with msg_id.h)
    int64_t now = ustime();
    if (now == store->last_ts) {
        store->last_seq++;
    } else {
        store->last_ts = now;
        store->last_seq = 1;
    }
    id->timestamp = now;
    id->sequence = store->last_seq;

    // write: [msg_id(16B)] [data_len(4B)] [data(NB)]
    uint8_t hdr[20];
    memcpy(hdr, id, sizeof(msg_id_t));
    uint32_t data_len = (uint32_t)len;
    memcpy(hdr + 16, &data_len, sizeof(uint32_t));

    size_t n1 = fwrite(hdr, sizeof(hdr), 1, store->fp);
    size_t n2 = (len > 0) ? fwrite(data, len, 1, store->fp) : 1;
    if (n1 != 1 || n2 != 1) return -1;
    fflush(store->fp);
    fsync(fileno(store->fp));

    *offset = store->offset;
    store->offset += sizeof(hdr) + len;
    return 0;
}

int storage_read(storage_t* store, int64_t offset, uint8_t* buf, int64_t* len) {
    if (!store || !store->fp) return -1;
    fseek(store->fp, offset, SEEK_SET);
    // read header
    uint8_t hdr[20];
    if (fread(hdr, sizeof(hdr), 1, store->fp) != 1) return -1;
    uint32_t data_len;
    memcpy(&data_len, hdr + 16, sizeof(uint32_t));
    if (data_len > (uint32_t)*len) return -1;
    if (fread(buf, data_len, 1, store->fp) != 1) return -1;
    *len = data_len;
    return 0;
}

int64_t storage_tail_offset(storage_t* store) {
    if (!store) return -1;
    return store->offset;
}

void storage_close(storage_t* store) {
    if (!store) return;
    if (store->fp) fclose(store->fp);
    ez_free(store);
}
