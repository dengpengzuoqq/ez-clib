#ifndef MQ_MQ_H
#define MQ_MQ_H

#include <stdint.h>
#include <stddef.h>
#include "proto/msg_id.h"
#include "server/session.h"

// Batch message: pointer into MQ's ring buffer (valid until next publish)
typedef struct mq_batch_msg_s {
    msg_id_t id;
    const uint8_t* data;
    size_t data_len;
} mq_batch_msg_t;

#define MQ_RING_SIZE 65536
#define MQ_MAX_BATCH 256

typedef struct mq_s mq_t;

mq_t* mq_create(int window_ms);
int mq_publish(mq_t* mq, const msg_id_t* id, const char** symbols, int sym_count,
               const uint8_t* data, size_t data_len);
int mq_subscribe(mq_t* mq, session_t* session, const msg_id_t* last_id,
                 const char** symbols, int sym_count);
int mq_unsubscribe(mq_t* mq, session_t* session, const char** symbols, int sym_count);

// Poll next single message matching session's subscriptions and > last_msg_id
int mq_poll(mq_t* mq, session_t* session,
            const uint8_t** out_data, size_t* out_len,
            msg_id_t* last_pushed_id);

// Poll a batch of messages (sorted by msg_id), returns count
int mq_poll_batch(mq_t* mq, session_t* session,
                  mq_batch_msg_t* batch, int max_count,
                  msg_id_t* last_pushed_id);

// Get the minimum msg_id in the ring buffer (for consumer lag detection)
int mq_min_id(mq_t* mq, msg_id_t* out_id);

void mq_destroy(mq_t* mq);

#endif // MQ_MQ_H
