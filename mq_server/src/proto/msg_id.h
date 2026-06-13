#ifndef MQ_MSG_ID_H
#define MQ_MSG_ID_H

#include <stdint.h>
#include <string.h>
#include "ez_util.h"

/**
 * 消息ID结构体
 * 全局唯一，由时间戳和序列号组成
 * 时间戳精度为微秒，提供更高精度的时间排序
 */
typedef struct msg_id_s {
    int64_t timestamp;  // 时间戳（微秒）
    int64_t sequence;   // 自增序列号
} msg_id_t;

/**
 * 比较两个 msg_id
 * @return -1 if a < b, 0 if a == b, 1 if a > b
 */
static inline int msg_id_cmp(const msg_id_t *a, const msg_id_t *b) {
    if (a->timestamp < b->timestamp) return -1;
    if (a->timestamp > b->timestamp) return 1;
    if (a->sequence < b->sequence) return -1;
    if (a->sequence > b->sequence) return 1;
    return 0;
}

/**
 * 检查 msg_id 是否为 0
 */
static inline int msg_id_is_zero(const msg_id_t *id) {
    return id->timestamp == 0 && id->sequence == 0;
}

/**
 * 赋值 msg_id
 */
static inline void msg_id_assign(msg_id_t *dst, const msg_id_t *src) {
    dst->timestamp = src->timestamp;
    dst->sequence = src->sequence;
}

/**
 * 清零 msg_id
 */
static inline void msg_id_zero(msg_id_t *id) {
    id->timestamp = 0;
    id->sequence = 0;
}

/**
 * 生成新的 msg_id
 * 使用当前时间（微秒）和序列号
 * @param seq 序列号
 * @return 新的 msg_id
 */
static inline msg_id_t msg_id_new(int64_t seq) {
    msg_id_t id;
    id.timestamp = ustime();  // 微秒时间戳
    id.sequence = seq;
    return id;
}

#endif // MQ_MSG_ID_H
