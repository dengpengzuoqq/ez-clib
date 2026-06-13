#include "server/pipeline.h"
#include "server/protocol.h"
#include "proto/messages.pb-c.h"
#include <lzma.h>
#include <stdlib.h>
#include <string.h>

int xz_compress(const uint8_t* input, size_t input_len,
                uint8_t* output, size_t* output_len) {
    lzma_options_lzma opt;
    lzma_lzma_preset(&opt, 1); // level 1

    lzma_stream strm = LZMA_STREAM_INIT;
    lzma_ret ret = lzma_alone_encoder(&strm, &opt);
    if (ret != LZMA_OK) return -1;

    strm.next_in = input;
    strm.avail_in = input_len;
    strm.next_out = output;
    strm.avail_out = *output_len;

    ret = lzma_code(&strm, LZMA_FINISH);
    lzma_end(&strm);

    if (ret != LZMA_STREAM_END) return -1;
    *output_len = strm.total_out;
    return 0;
}

int xz_decompress(const uint8_t* input, size_t input_len,
                  uint8_t* output, size_t* output_len) {
    lzma_stream strm = LZMA_STREAM_INIT;
    lzma_ret ret = lzma_alone_decoder(&strm, UINT64_MAX);
    if (ret != LZMA_OK) return -1;

    strm.next_in = input;
    strm.avail_in = input_len;
    strm.next_out = output;
    strm.avail_out = *output_len;

    ret = lzma_code(&strm, LZMA_FINISH);
    lzma_end(&strm);

    if (ret != LZMA_STREAM_END && ret != LZMA_OK) return -1;
    *output_len = strm.total_out;
    return 0;
}

int packet_encode(int type, const uint8_t* body, size_t body_len,
                  uint8_t* out, size_t* out_len) {
    Mq__Packet pkt = MQ__PACKET__INIT;
    pkt.type = type;
    pkt.body.data = (uint8_t*)body;
    pkt.body.len = body_len;

    size_t size = mq__packet__get_packed_size(&pkt);
    if (size > *out_len) return -1;
    mq__packet__pack(&pkt, out);
    *out_len = size;
    return 0;
}

int pipeline_encode(int pkt_type, const uint8_t* body, size_t body_len,
                    uint8_t* out, size_t* out_len) {
    // Step 1: Protobuf encode
    uint8_t proto_buf[65536];
    size_t proto_len = sizeof(proto_buf);
    if (packet_encode(pkt_type, body, body_len, proto_buf, &proto_len) != 0) {
        return -1;
    }

    // Step 2: XZ compress
    uint8_t xz_buf[65536];
    size_t xz_len = sizeof(xz_buf);
    if (xz_compress(proto_buf, proto_len, xz_buf, &xz_len) != 0) {
        return -1;
    }

    // Step 3: Frame encode
    if (FRAME_HEADER_SIZE + xz_len > *out_len) {
        return -1;
    }
    int frame_len = frame_encode(xz_buf, xz_len, out);
    *out_len = frame_len;
    return 0;
}

int pipeline_decode(const uint8_t* frame, size_t frame_len,
                    int* pkt_type, uint8_t* body, size_t* body_len) {
    // Step 1: Frame decode
    uint8_t* xz_data = NULL;
    uint32_t xz_len = 0;
    uint32_t consumed = 0;
    int ret = frame_decode((uint8_t*)frame, frame_len, &consumed, &xz_data, &xz_len);
    if (ret != 1) return -1;

    // Step 2: XZ decompress
    uint8_t proto_buf[65536];
    size_t proto_len = sizeof(proto_buf);
    if (xz_decompress(xz_data, xz_len, proto_buf, &proto_len) != 0) {
        return -1;
    }

    // Step 3: Protobuf decode
    Mq__Packet* pkt = mq__packet__unpack(NULL, proto_len, proto_buf);
    if (!pkt) return -1;

    *pkt_type = pkt->type;
    if (pkt->body.len > *body_len) {
        mq__packet__free_unpacked(pkt, NULL);
        return -1;
    }
    memcpy(body, pkt->body.data, pkt->body.len);
    *body_len = pkt->body.len;
    mq__packet__free_unpacked(pkt, NULL);
    return 0;
}
