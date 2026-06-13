#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "mq/mq.h"
#include "server/session.h"

TEST(mq, publish_poll) {
    mq_t* mq = mq_create(10);
    session_t* s = session_create(1);

    ASSERT_EQ(mq != NULL, 1);
    ASSERT_EQ(s != NULL, 1);

    // Subscribe session
    const char* syms[] = {"AAPL"};
    msg_id_t last = {0, 0};
    mq_subscribe(mq, s, &last, syms, 1);

    // Publish message
    msg_id_t id = {1000, 1};
    uint8_t data[] = "test data";
    ASSERT_EQ(mq_publish(mq, &id, syms, 1, data, sizeof(data)), 0);

    // Poll
    const uint8_t* out_data = NULL;
    size_t out_len = 0;
    msg_id_t last_id;
    int ret = mq_poll(mq, s, &out_data, &out_len, &last_id);
    ASSERT_EQ(ret, 1);
    ASSERT_EQ(out_len, sizeof(data));
    ASSERT_EQ(memcmp(out_data, data, out_len), 0);

    session_destroy(s);
    mq_destroy(mq);
}

TEST(mq, poll_batch_sorted) {
    mq_t* mq = mq_create(10);
    session_t* s = session_create(1);

    const char* syms[] = {"AAPL"};
    msg_id_t last = {0, 0};
    mq_subscribe(mq, s, &last, syms, 1);

    // Publish messages in non-sorted order
    msg_id_t id1 = {3000, 1};
    msg_id_t id2 = {1000, 1};
    msg_id_t id3 = {2000, 1};
    uint8_t d1[] = "msg1";
    uint8_t d2[] = "msg2";
    uint8_t d3[] = "msg3";

    ASSERT_EQ(mq_publish(mq, &id1, syms, 1, d1, sizeof(d1)), 0);
    ASSERT_EQ(mq_publish(mq, &id2, syms, 1, d2, sizeof(d2)), 0);
    ASSERT_EQ(mq_publish(mq, &id3, syms, 1, d3, sizeof(d3)), 0);

    // Poll batch - should be sorted by msg_id
    mq_batch_msg_t batch[16];
    msg_id_t last_id;
    int count = mq_poll_batch(mq, s, batch, 16, &last_id);
    ASSERT_EQ(count, 3);

    // Verify sorted order
    ASSERT_EQ(batch[0].id.timestamp, 1000);
    ASSERT_EQ(batch[1].id.timestamp, 2000);
    ASSERT_EQ(batch[2].id.timestamp, 3000);

    // Verify data
    ASSERT_EQ(memcmp(batch[0].data, d2, sizeof(d2)), 0);
    ASSERT_EQ(memcmp(batch[1].data, d3, sizeof(d3)), 0);
    ASSERT_EQ(memcmp(batch[2].data, d1, sizeof(d1)), 0);

    session_destroy(s);
    mq_destroy(mq);
}

TEST(mq, ring_buffer_eviction) {
    mq_t* mq = mq_create(10);
    session_t* s = session_create(1);

    const char* syms[] = {"AAPL"};
    msg_id_t last = {0, 0};
    mq_subscribe(mq, s, &last, syms, 1);

    // Publish RING_SIZE+1 messages (the first should be evicted)
    for (int i = 0; i < MQ_RING_SIZE + 1; i++) {
        msg_id_t id = {1000 + i, 1};
        uint8_t data[8];
        memcpy(data, &i, sizeof(i));
        ASSERT_EQ(mq_publish(mq, &id, syms, 1, data, sizeof(data)), 0);
    }

    // The first message should be evicted, poll should skip it
    const uint8_t* out_data = NULL;
    size_t out_len = 0;
    msg_id_t pushed_id;

    // Poll with last_msg_id = 0 should find message at index 1 (index 0 evicted)
    // Since we poll sequentially, it will get msg at index 1
    int ret = mq_poll(mq, s, &out_data, &out_len, &pushed_id);
    ASSERT_EQ(ret, 1);
    // The evicted message was at write_pos 0, so remaining starts from write_pos 1
    // With last_msg_id=0, it should find the oldest surviving message
    ASSERT_EQ(pushed_id.timestamp >= 1000 + 1, 1); // at least the second message

    session_destroy(s);
    mq_destroy(mq);
}

TEST(mq, no_match_symbol) {
    mq_t* mq = mq_create(10);
    session_t* s = session_create(1);

    // Subscribe to AAPL
    const char* syms[] = {"AAPL"};
    msg_id_t last = {0, 0};
    mq_subscribe(mq, s, &last, syms, 1);

    // Publish message for TSLA
    msg_id_t id = {1000, 1};
    const char* pub_syms[] = {"TSLA"};
    uint8_t data[] = "tsla data";
    ASSERT_EQ(mq_publish(mq, &id, pub_syms, 1, data, sizeof(data)), 0);

    // Poll - should find nothing
    const uint8_t* out_data = NULL;
    size_t out_len = 0;
    msg_id_t pushed_id;
    int ret = mq_poll(mq, s, &out_data, &out_len, &pushed_id);
    ASSERT_EQ(ret, 0);

    session_destroy(s);
    mq_destroy(mq);
}

TEST(mq, min_id) {
    mq_t* mq = mq_create(10);

    msg_id_t id1 = {5000, 1};
    msg_id_t id2 = {3000, 1};
    msg_id_t id3 = {7000, 1};
    const char* syms[] = {"AAPL"};
    uint8_t data[] = "x";
    mq_publish(mq, &id1, syms, 1, data, sizeof(data));
    mq_publish(mq, &id2, syms, 1, data, sizeof(data));
    mq_publish(mq, &id3, syms, 1, data, sizeof(data));

    msg_id_t min_id;
    ASSERT_EQ(mq_min_id(mq, &min_id), 0);
    ASSERT_EQ(min_id.timestamp, 3000);

    mq_destroy(mq);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(mq, publish_poll);
    SUITE_ADD_TEST(mq, poll_batch_sorted);
    SUITE_ADD_TEST(mq, ring_buffer_eviction);
    SUITE_ADD_TEST(mq, no_match_symbol);
    SUITE_ADD_TEST(mq, min_id);
    run_default_suite();
    return 0;
}
