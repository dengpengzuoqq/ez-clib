#include "server/protocol.h"
#include <string.h>
#include <arpa/inet.h>

int frame_encode(const uint8_t* data, uint32_t data_len, uint8_t* out_buf) {
    frame_header_t* hdr = (frame_header_t*)out_buf;
    hdr->magic = htons(FRAME_MAGIC);
    hdr->length = htonl(data_len);
    memcpy(out_buf + FRAME_HEADER_SIZE, data, data_len);
    return FRAME_HEADER_SIZE + data_len;
}

int frame_decode(uint8_t* buf, uint32_t buf_len, uint32_t* consumed,
                 uint8_t** out_data, uint32_t* out_len) {
    *consumed = 0;
    *out_data = NULL;
    *out_len = 0;

    if (buf_len < FRAME_HEADER_SIZE) return 0; // need more data

    frame_header_t* hdr = (frame_header_t*)buf;
    if (ntohs(hdr->magic) != FRAME_MAGIC) return -1; // invalid frame

    uint32_t data_len = ntohl(hdr->length);
    uint32_t total = FRAME_HEADER_SIZE + data_len;
    if (buf_len < total) return 0; // incomplete frame

    *consumed = total;
    *out_data = buf + FRAME_HEADER_SIZE;
    *out_len = data_len;
    return 1;
}
