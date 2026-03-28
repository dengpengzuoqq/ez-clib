#ifndef MQ_MQ_H
#define MQ_MQ_H

#include <stdint.h>
#include <stddef.h>
#include "proto/msg_id.h"
#include "server/session.h"

typedef struct mq_s mq_t;

mq_t* mq_create(int window_ms);
int mq_publish(mq_t* mq, const msg_id_t* id, const char** symbols, int sym_count,
               const uint8_t* data, size_t data_len);
int mq_subscribe(mq_t* mq, session_t* session, const msg_id_t* last_id,
                 const char** symbols, int sym_count);
int mq_unsubscribe(mq_t* mq, session_t* session, const char** symbols, int sym_count);
int mq_poll(mq_t* mq, session_t* session,
            const uint8_t** out_data, size_t* out_len,
            msg_id_t* last_pushed_id);
void mq_destroy(mq_t* mq);

#endif // MQ_MQ_H
