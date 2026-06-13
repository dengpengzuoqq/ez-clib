#include "storage/index.h"
#include "storage/wal.h"
#include "ez_hash.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Index key: symbol(固定16B) + msg_id(16B) = 32B
#define INDEX_SYM_LEN 16

// Index file format:
// Header: magic(4B) + version(4B) + count(4B) = 12 bytes
// Each entry: index_key_t(32B) + offset(8B) = 40 bytes
#define INDEX_MAGIC  0x49445830  // "IDX0"
#define INDEX_VERSION 1

typedef struct index_key_s {
    char symbol[INDEX_SYM_LEN];
    msg_id_t id;
} index_key_t;

typedef struct index_val_s {
    int64_t offset;
} index_val_t;

// linked list node for tracking all entries (enables iteration + cleanup)
typedef struct index_node_s {
    index_key_t* key;
    index_val_t* val;
    struct index_node_s* next;
} index_node_t;

struct index_s {
    hash_t* hash;
    char path[512];
    index_node_t* head;  // linked list of all entries
    int count;
};

static uint32_t index_key_hash(const void* key) {
    return MurmurHash3_x86_32(key, sizeof(index_key_t), 0x12345678);
}

static int index_key_cmp(const void* a, const void* b) {
    return memcmp(a, b, sizeof(index_key_t)) == 0;
}

index_t* index_open(const char* path) {
    index_t* idx = ez_calloc(1, sizeof(index_t));
    if (!idx) return NULL;
    strncpy(idx->path, path, sizeof(idx->path) - 1);
    idx->hash = hash_create(index_key_cmp, index_key_hash, 1024);
    if (!idx->hash) {
        ez_free(idx);
        return NULL;
    }

    // try to load from index file
    FILE* fp = fopen(path, "rb");
    if (fp) {
        uint32_t magic, version, count;
        if (fread(&magic, 4, 1, fp) == 1 &&
            fread(&version, 4, 1, fp) == 1 &&
            fread(&count, 4, 1, fp) == 1 &&
            magic == INDEX_MAGIC && version == INDEX_VERSION) {
            for (uint32_t i = 0; i < count; i++) {
                index_key_t key;
                int64_t offset;
                if (fread(&key, sizeof(index_key_t), 1, fp) != 1) break;
                if (fread(&offset, sizeof(int64_t), 1, fp) != 1) break;

                index_key_t* k = ez_malloc(sizeof(index_key_t));
                *k = key;

                index_val_t* v = ez_malloc(sizeof(index_val_t));
                v->offset = offset;

                hash_put(idx->hash, k, v);

                index_node_t* node = ez_malloc(sizeof(index_node_t));
                node->key = k;
                node->val = v;
                node->next = idx->head;
                idx->head = node;
                idx->count++;
            }
        }
        fclose(fp);
    }

    return idx;
}

int index_add(index_t* idx, const char* symbol, const msg_id_t* id, int64_t offset) {
    if (!idx) return -1;

    index_key_t* key = ez_malloc(sizeof(index_key_t));
    memset(key->symbol, 0, INDEX_SYM_LEN);
    strncpy(key->symbol, symbol, INDEX_SYM_LEN - 1);
    key->id = *id;

    // remove old entry if exists, free old val
    void* old_val = hash_del(idx->hash, key);
    if (old_val) {
        ez_free(old_val);
        // remove old key from linked list
        index_node_t** pp = &idx->head;
        while (*pp) {
            if (index_key_cmp((*pp)->key, key)) {
                index_node_t* old = *pp;
                *pp = old->next;
                ez_free(old->key);
                ez_free(old);
                idx->count--;
                break;
            }
            pp = &(*pp)->next;
        }
    }

    index_val_t* val = ez_malloc(sizeof(index_val_t));
    val->offset = offset;

    hash_put(idx->hash, key, val);

    // add to linked list
    index_node_t* node = ez_malloc(sizeof(index_node_t));
    node->key = key;
    node->val = val;
    node->next = idx->head;
    idx->head = node;
    idx->count++;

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

    FILE* fp = fopen(idx->path, "wb");
    if (!fp) return -1;

    uint32_t magic = INDEX_MAGIC;
    uint32_t version = INDEX_VERSION;
    uint32_t count = (uint32_t)idx->count;
    fwrite(&magic, 4, 1, fp);
    fwrite(&version, 4, 1, fp);
    fwrite(&count, 4, 1, fp);

    // iterate linked list
    index_node_t* node = idx->head;
    while (node) {
        fwrite(node->key, sizeof(index_key_t), 1, fp);
        fwrite(&node->val->offset, sizeof(int64_t), 1, fp);
        node = node->next;
    }

    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    return 0;
}

int index_recover_from_wal(index_t* idx, const char* wal_path) {
    if (!idx) return -1;
    wal_t* wal = wal_open(wal_path);
    if (!wal) return -1;

    int max_entries = 8192;
    wal_entry_t* entries = ez_malloc(sizeof(wal_entry_t) * max_entries);
    int count = wal_replay(wal, entries, max_entries);

    for (int i = 0; i < count; i++) {
        wal_entry_t* e = &entries[i];
        msg_id_t id;
        id.timestamp = e->timestamp;
        id.sequence = e->sequence;
        index_add(idx, e->symbol, &id, e->offset);
    }

    ez_free(entries);
    wal_close(wal);
    return count;
}

void index_close(index_t* idx) {
    if (!idx) return;

    // free all entries from linked list (key + val)
    index_node_t* node = idx->head;
    while (node) {
        index_node_t* next = node->next;
        ez_free(node->key);
        ez_free(node->val);
        ez_free(node);
        node = next;
    }

    hash_destroy(idx->hash);
    ez_free(idx);
}
