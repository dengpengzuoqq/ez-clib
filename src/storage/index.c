#include "storage/index.h"
#include "storage/wal.h"
#include "ez_hash.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Index key: symbol(固定16B) + msg_id(16B) = 32B
#define INDEX_SYM_LEN 16

typedef struct index_key_s {
    char symbol[INDEX_SYM_LEN];
    msg_id_t id;
} index_key_t;

// Index value
typedef struct index_val_s {
    int64_t offset;
} index_val_t;

struct index_s {
    hash_t* hash;
    char path[512];
};

static uint32_t index_key_hash(const void* key) {
    return MurmurHash3_x86_32(key, sizeof(index_key_t), 0x12345678);
}

static int index_key_cmp(const void* a, const void* b) {
    return memcmp(a, b, sizeof(index_key_t)) == 0;
}

index_t* index_open(const char* path) {
    index_t* idx = calloc(1, sizeof(index_t));
    if (!idx) return NULL;
    strncpy(idx->path, path, sizeof(idx->path) - 1);
    idx->hash = hash_create(index_key_cmp, index_key_hash, 1024);
    if (!idx->hash) {
        free(idx);
        return NULL;
    }
    return idx;
}

int index_add(index_t* idx, const char* symbol, const msg_id_t* id, int64_t offset) {
    if (!idx) return -1;

    index_key_t* key = ez_malloc(sizeof(index_key_t));
    memset(key->symbol, 0, INDEX_SYM_LEN);
    strncpy(key->symbol, symbol, INDEX_SYM_LEN - 1);
    key->id = *id;

    index_val_t* val = ez_malloc(sizeof(index_val_t));
    val->offset = offset;

    // remove old if exists
    hash_del(idx->hash, key);
    hash_put(idx->hash, key, val);
    return 0;
}

int index_lookup(index_t* idx, const char* symbol, const msg_id_t* id, int64_t* offset) {
    if (!idx) return -1;

    index_key_t key;
    memset(key.symbol, 0, INDEX_SYM_LEN);
    strncpy(key.symbol, symbol, INDEX_SYM_LEN - 1);
    key.id = *id;

    index_val_t* val = hash_get(idx->hash, &key);
    if (!val) return -1;
    *offset = val->offset;
    return 0;
}

int index_flush(index_t* idx) {
    if (!idx) return -1;
    // TODO: serialize hash to index file
    return 0;
}

int index_recover_from_wal(index_t* idx, const char* wal_path) {
    if (!idx) return -1;
    wal_t* wal = wal_open(wal_path);
    if (!wal) return -1;

    wal_entry_t entries[4096];
    wal_replay(wal, entries, 4096);
    wal_close(wal);
    return 0;
}

void index_close(index_t* idx) {
    if (!idx) return;
    hash_destroy(idx->hash);
    free(idx);
}
