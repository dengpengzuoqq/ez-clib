#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/protocol.h"

TEST(frame, encode) {
    uint8_t payload[] = {0x01, 0x02, 0x03, 0x04};
    uint8_t out[FRAME_HEADER_SIZE + sizeof(payload)];
    int ret = frame_encode(payload, sizeof(payload), out);

    ASSERT_EQ(ret, FRAME_HEADER_SIZE + (int)sizeof(payload));
    // check magic
    ASSERT_EQ(out[0], 0xCA);
    ASSERT_EQ(out[1], 0xFE);
}

TEST(frame, roundtrip) {
    uint8_t payload[256];
    for (int i = 0; i < 256; i++) payload[i] = (uint8_t)i;

    uint8_t frame[FRAME_HEADER_SIZE + 256];
    int frame_len = frame_encode(payload, 256, frame);

    uint8_t* decoded_data = NULL;
    uint32_t decoded_len = 0;
    uint32_t consumed = 0;
    int ret = frame_decode(frame, frame_len, &consumed, &decoded_data, &decoded_len);

    ASSERT_EQ(ret, 1);
    ASSERT_EQ(consumed, (uint32_t)frame_len);
    ASSERT_EQ(decoded_len, 256);
    ASSERT_EQ(memcmp(payload, decoded_data, 256), 0);
}

TEST(frame, incomplete) {
    uint8_t incomplete[] = {0xCA, 0xFE, 0x00, 0x00, 0x01, 0x00}; // claims length=256 but only 1 byte data
    uint8_t* out_data = NULL;
    uint32_t out_len = 0;
    uint32_t consumed = 0;

    int ret = frame_decode(incomplete, sizeof(incomplete), &consumed, &out_data, &out_len);
    ASSERT_EQ(ret, 0); // need more data
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(frame, encode);
    SUITE_ADD_TEST(frame, roundtrip);
    SUITE_ADD_TEST(frame, incomplete);
    run_default_suite();
    return 0;
}
