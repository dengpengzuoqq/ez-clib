#include "mq/mq.h"
#include <stdlib.h>
#include <string.h>

#define MAX_MSGS 65536
#define MAX_SYMBOLS_PER_MSG 8

typedef struct mq_msg_s {
    msg_id_t id;
    char symbols[MAX_SYMBOLS_PER_MSG][16];
    int sym_count;
    uint8_t* data;
    size_t data_len;
} mq_msg_t;

struct mq_s {
    mq_msg_t msgs[MAX_MSGS];
    int msg_count;
    int window_ms;
};

mq_t* mq_create(int window_ms) {
    mq_t* mq = calloc(1, sizeof(mq_t));
    if (mq) mq->window_ms = window_ms;
    return mq;
}

int mq_publish(mq_t* mq, const msg_id_t* id, const char** symbols, int sym_count,
               const uint8_t* data, size_t data_len) {
    if (!mq || !id || !data) return -1;
    if (mq->msg_count >= MAX_MSGS) return -1;
    if (sym_count > MAX_SYMBOLS_PER_MSG) sym_count = MAX_SYMBOLS_PER_MSG;

    mq_msg_t* msg = &mq->msgs[mq->msg_count];
    msg->id = *id;
    msg->sym_count = sym_count;
    for (int i = 0; i < sym_count; i++) {
        strncpy(msg->symbols[i], symbols[i], 15);
        msg->symbols[i][15] = '\0';
    }
    msg->data = malloc(data_len);
    memcpy(msg->data, data, data_len);
    msg->data_len = data_len;
    mq->msg_count++;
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

    // Find first message matching session's symbols and > last_msg_id
    for (int i = 0; i < mq->msg_count; i++) {
        mq_msg_t* msg = &mq->msgs[i];
        if (msg_id_cmp(&msg->id, &session->last_msg_id) > 0) {
            // Check symbol match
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

void mq_destroy(mq_t* mq) {
    if (!mq) return;
    for (int i = 0; i < mq->msg_count; i++) {
        free(mq->msgs[i].data);
    }
    free(mq);
}
