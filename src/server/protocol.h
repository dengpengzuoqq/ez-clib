#ifndef MQ_PROTOCOL_H
#define MQ_PROTOCOL_H

#include <stdint.h>
#include "proto/msg_id.h"

// ========== 帧格式 ==========
#define FRAME_MAGIC 0xCAFE

typedef struct frame_header_s {
    uint16_t magic;   // network byte order (big-endian)
    uint32_t length;  // network byte order (big-endian)
} __attribute__((packed)) frame_header_t;

#define FRAME_HEADER_SIZE sizeof(frame_header_t)

// ========== 消息类型 ==========
typedef enum {
    PKT_AUTH_REQ = 0,
    PKT_AUTH_RESP = 1,
    PKT_SUB_REQ = 2,
    PKT_SUB_RESP = 3,
    PKT_UNSUB_REQ = 4,
    PKT_DATA_PUSH = 5,
    PKT_DATA_WRITE = 6,
    PKT_HEARTBEAT = 7,
    PKT_UNSUB_RESP = 8,
} packet_type_t;

// ========== 帧编解码 ==========

/**
 * 将 data 编码为 magic(2B) + length(4B) + data(N) 格式
 * @param data 数据
 * @param data_len 数据长度
 * @param out_buf 输出缓冲区（调用者保证至少 FRAME_HEADER_SIZE + data_len 大小）
 * @return 编码后的总帧长度
 */
int frame_encode(const uint8_t* data, uint32_t data_len, uint8_t* out_buf);

/**
 * 从 buffer 中尝试解码一帧
 * @param buf 输入缓冲区
 * @param buf_len 缓冲区长度
 * @param consumed 输出：已消耗的字节数
 * @param out_data 输出：解码后的数据指针（指向 buf 内部）
 * @param out_len 输出：数据长度
 * @return 0=需要更多数据, 1=解码成功, -1=帧格式错误
 */
int frame_decode(uint8_t* buf, uint32_t buf_len, uint32_t* consumed,
                 uint8_t** out_data, uint32_t* out_len);

#endif // MQ_PROTOCOL_H
