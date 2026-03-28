#ifndef MQ_PIPELINE_H
#define MQ_PIPELINE_H

#include <stdint.h>
#include <stddef.h>

// XZ 压缩 (level 1 速度优先)
int xz_compress(const uint8_t* input, size_t input_len,
                uint8_t* output, size_t* output_len);

// XZ 解压
int xz_decompress(const uint8_t* input, size_t input_len,
                  uint8_t* output, size_t* output_len);

// Protobuf Packet 封装: type + body → 序列化
int packet_encode(int type, const uint8_t* body, size_t body_len,
                  uint8_t* out, size_t* out_len);

// 完整 Pipeline 编码: protobuf → xz → frame
int pipeline_encode(int pkt_type, const uint8_t* body, size_t body_len,
                    uint8_t* out, size_t* out_len);

// 完整 Pipeline 解码: frame → xz → protobuf
int pipeline_decode(const uint8_t* frame, size_t frame_len,
                    int* pkt_type, uint8_t* body, size_t* body_len);

#endif // MQ_PIPELINE_H
