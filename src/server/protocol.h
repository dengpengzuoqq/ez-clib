#ifndef MQ_PROTOCOL_H
#define MQ_PROTOCOL_H

#include <stdint.h>

#define FRAME_MAGIC 0xCAFE

typedef struct frame_header_s {
    uint16_t magic;
    uint32_t length;
} __attribute__((packed)) frame_header_t;

#endif // MQ_PROTOCOL_H
