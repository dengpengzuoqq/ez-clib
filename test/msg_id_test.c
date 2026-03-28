#include "proto/msg_id.h"
#include "ez_test.h"
#include <stdio.h>

TEST(msg_id, cmp_test) {
    msg_id_t a = {1000, 1};
    msg_id_t b = {1000, 2};
    msg_id_t c = {2000, 1};
    msg_id_t d = {1000, 1};

    ASSERT_EQ(msg_id_cmp(&a, &b), -1);  // a < b (same ts, seq diff)
    ASSERT_EQ(msg_id_cmp(&b, &a), 1);   // b > a
    ASSERT_EQ(msg_id_cmp(&a, &c), -1);  // a < c (ts diff)
    ASSERT_EQ(msg_id_cmp(&c, &a), 1);   // c > a
    ASSERT_EQ(msg_id_cmp(&a, &d), 0);   // a == d
}

TEST(msg_id, is_zero_test) {
    msg_id_t zero = {0, 0};
    msg_id_t non_zero = {1000, 1};

    ASSERT_EQ(msg_id_is_zero(&zero), 1);
    ASSERT_EQ(msg_id_is_zero(&non_zero), 0);
}

TEST(msg_id, assign_test) {
    msg_id_t src = {12345, 67890};
    msg_id_t dst;

    msg_id_assign(&dst, &src);

    ASSERT_EQ(dst.timestamp, src.timestamp);
    ASSERT_EQ(dst.sequence, src.sequence);
}

TEST(msg_id, zero_test) {
    msg_id_t id = {12345, 67890};

    msg_id_zero(&id);

    ASSERT_EQ(id.timestamp, 0);
    ASSERT_EQ(id.sequence, 0);
}

int main(int argc, char **argv) {
    init_default_suite();
    SUITE_ADD_TEST(msg_id, cmp_test);
    SUITE_ADD_TEST(msg_id, is_zero_test);
    SUITE_ADD_TEST(msg_id, assign_test);
    SUITE_ADD_TEST(msg_id, zero_test);
    run_default_suite();
    return 0;
}
