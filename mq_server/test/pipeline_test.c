#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ez_test.h"
#include "server/pipeline.h"
#include "server/protocol.h"
#include "proto/messages.pb-c.h"

TEST(pipeline, encode_decode_roundtrip) {
    // Create a heartbeat packet
    Mq__Heartbeat hb = MQ__HEARTBEAT__INIT;
    hb.timestamp = 1234567890;
    size_t body_len = mq__heartbeat__get_packed_size(&hb);

    uint8_t* body = malloc(body_len);
    mq__heartbeat__pack(&hb, body);

    // Full pipeline encode
    uint8_t frame[4096];
    size_t frame_len = sizeof(frame);
    ASSERT_EQ(pipeline_encode(PKT_HEARTBEAT, body, body_len, frame, &frame_len), 0);

    // Full pipeline decode
    int pkt_type = 0;
    uint8_t decoded_body[4096];
    size_t decoded_len = sizeof(decoded_body);
    ASSERT_EQ(pipeline_decode(frame, frame_len, &pkt_type, decoded_body, &decoded_len), 0);
    ASSERT_EQ(pkt_type, PKT_HEARTBEAT);

    // Verify decoded heartbeat
    Mq__Heartbeat* hb2 = mq__heartbeat__unpack(NULL, decoded_len, decoded_body);
    ASSERT_EQ(hb2 != NULL, 1);
    ASSERT_EQ(hb2->timestamp, 1234567890);
    mq__heartbeat__free_unpacked(hb2, NULL);

    free(body);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(pipeline, encode_decode_roundtrip);
    run_default_suite();
    return 0;
}
