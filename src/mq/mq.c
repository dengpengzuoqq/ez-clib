#include "mq/mq.h"
#include "ez_malloc.h"
#include <stdlib.h>
#include <string.h>

#define RING_SIZE 65536
#define MAX_SYMBOLS_PER_MSG 8

typedef struct mq_msg_s {
    msg_id_t id;
    char symbols[MAX_SYMBOLS_PER_MSG][16];
    int sym_count;
    uint8_t* data;
    size_t data_len;
} mq_msg_t;

struct mq_s {
    mq_msg_t ring[RING_SIZE];
    int write_pos;      // next write position
    int count;          // total messages written (monotonic)
    int window_ms;
};

mq_t* mq_create(int window_ms) {
    mq_t* mq = ez_calloc(1, sizeof(mq_t));
    if (mq) mq->window_ms = window_ms;
    return mq;
}

int mq_publish(mq_t* mq, const msg_id_t* id, const char** symbols, int sym_count,
               const uint8_t* data, size_t data_len) {
    if (!mq || !id || !data) return -1;
    if (sym_count > MAX_SYMBOLS_PER_MSG) sym_count = MAX_SYMBOLS_PER_MSG;

    int pos = mq->write_pos % RING_SIZE;

    // Free old data at this slot (ring buffer eviction)
    if (mq->ring[pos].data) {
        ez_free(mq->ring[pos].data);
    }

    mq_msg_t* msg = &mq->ring[pos];
    msg->id = *id;
    msg->sym_count = sym_count;
    for (int i = 0; i < sym_count; i++) {
        strncpy(msg->symbols[i], symbols[i], 15);
        msg->symbols[i][15] = '\0';
    }
    msg->data = ez_malloc(data_len);
    memcpy(msg->data, data, data_len);
    msg->data_len = data_len;

    mq->write_pos++;
    mq->count++;
    return 0;
}

int mq_subscribe(mq_t* mq, session_t* session, const msg_id_t* last_id,
                 const char** symbols, int sym_count) {
    if (!mq || !session) return -1;
    for (int i = 0; i < sym_count; i++) {
        session_add_symbol(session, symbols[i]);
    }
    if (last_id) session->last_msg_id = *last_id;
    return 0;
}

int mq_unsubscribe(mq_t* mq, session_t* session, const char** symbols, int sym_count) {
    if (!mq || !session) return -1;
    for (int i = 0; i < sym_count; i++) {
        session_remove_symbol(session, symbols[i]);
    }
    return 0;
}

int mq_poll(mq_t* mq, session_t* session,
            const uint8_t** out_data, size_t* out_len,
            msg_id_t* last_pushed_id) {
    if (!mq || !session || !out_data) return -1;

    // Scan all active messages in ring buffer for first match
    int active = mq->count > RING_SIZE ? RING_SIZE : mq->count;
    int start = mq->count > RING_SIZE ? mq->write_pos : 0;

    for (int i = 0; i < active; i++) {
        mq_msg_t* msg = &mq->ring[(start + i) % RING_SIZE];
        if (msg_id_cmp(&msg->id, &session->last_msg_id) > 0) {
            for (int j = 0; j < msg->sym_count; j++) {
                if (session_has_symbol(session, msg->symbols[j])) {
                    *out_data = msg->data;
                    *out_len = msg->data_len;
                    *last_pushed_id = msg->id;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int batch_msg_cmp(const void* a, const void* b) {
    const mq_batch_msg_t* ma = (const mq_batch_msg_t*)a;
    const mq_batch_msg_t* mb = (const mq_batch_msg_t*)b;
    return msg_id_cmp(&ma->id, &mb->id);
}

int mq_poll_batch(mq_t* mq, session_t* session,
                  mq_batch_msg_t* batch, int max_count,
                  msg_id_t* last_pushed_id) {
    if (!mq || !session || !batch) return -1;

    int active = mq->count > RING_SIZE ? RING_SIZE : mq->count;
    int start = mq->count > RING_SIZE ? mq->write_pos : 0;

    // Collect all matching messages
    int count = 0;
    for (int i = 0; i < active && count < max_count; i++) {
        mq_msg_t* msg = &mq->ring[(start + i) % RING_SIZE];
        if (msg_id_cmp(&msg->id, &session->last_msg_id) > 0) {
            for (int j = 0; j < msg->sym_count; j++) {
                if (session_has_symbol(session, msg->symbols[j])) {
                    batch[count].id = msg->id;
                    batch[count].data = msg->data;
                    batch[count].data_len = msg->data_len;
                    count++;
                    break; // don't add same msg twice for different symbols
                }
            }
        }
    }

    // Sort by msg_id
    if (count > 1) {
        qsort(batch, count, sizeof(mq_batch_msg_t), batch_msg_cmp);
    }

    // Update last_pushed_id to the highest id in the batch
    if (count > 0 && last_pushed_id) {
        *last_pushed_id = batch[count - 1].id;
    }

    return count;
}

int mq_min_id(mq_t* mq, msg_id_t* out_id) {
    if (!mq || !out_id || mq->count == 0) return -1;

    int active = mq->count > RING_SIZE ? RING_SIZE : mq->count;
    int start = mq->count > RING_SIZE ? mq->write_pos : 0;

    // Find minimum msg_id in active ring
    msg_id_t min_id;
    int found = 0;
    for (int i = 0; i < active; i++) {
        mq_msg_t* msg = &mq->ring[(start + i) % RING_SIZE];
        if (!found || msg_id_cmp(&msg->id, &min_id) < 0) {
            min_id = msg->id;
            found = 1;
        }
    }

    if (found) {
        *out_id = min_id;
        return 0;
    }
    return -1;
}

void mq_destroy(mq_t* mq) {
    if (!mq) return;
    int active = mq->count > RING_SIZE ? RING_SIZE : mq->count;
    int start = mq->count > RING_SIZE ? mq->write_pos : 0;
    for (int i = 0; i < active; i++) {
        if (mq->ring[(start + i) % RING_SIZE].data) {
            ez_free(mq->ring[(start + i) % RING_SIZE].data);
        }
    }
    ez_free(mq);
}
