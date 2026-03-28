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

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(mq, publish_poll);
    run_default_suite();
    return 0;
}
