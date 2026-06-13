#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/storage.h"

TEST(storage, append_and_read) {
    const char* path = "/tmp/test_storage.data";
    storage_t* store = storage_open(path);
    ASSERT_EQ(store != NULL, 1);

    msg_id_t id1 = {1000, 1};
    msg_id_t id2 = {1000, 2};

    uint8_t data1[] = "hello";
    uint8_t data2[] = "world";

    int64_t offset1 = 0, offset2 = 0;
    ASSERT_EQ(storage_append(store, data1, sizeof(data1), &id1, &offset1), 0);
    ASSERT_EQ(storage_append(store, data2, sizeof(data2), &id2, &offset2), 0);
    ASSERT_EQ(offset1, 0);
    ASSERT_EQ(offset2 > offset1, 1);

    // read by offset
    uint8_t buf[64];
    int64_t len = sizeof(buf);
    ASSERT_EQ(storage_read(store, offset1, buf, &len), 0);
    ASSERT_EQ(len, (int64_t)sizeof(data1));
    ASSERT_EQ(memcmp(buf, data1, sizeof(data1)), 0);

    storage_close(store);
    unlink(path);
}

TEST(storage, reopen_and_append) {
    const char* path = "/tmp/test_storage2.data";
    storage_t* s1 = storage_open(path);
    msg_id_t id = {1000, 1};
    int64_t off = 0;
    uint8_t d[] = "test";
    storage_append(s1, d, sizeof(d), &id, &off);
    storage_close(s1);

    // reopen and append more
    storage_t* s2 = storage_open(path);
    int64_t off2 = 0;
    uint8_t d2[] = "more";
    storage_append(s2, d2, sizeof(d2), &id, &off2);
    ASSERT_EQ(off2 > 0, 1);
    storage_close(s2);

    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(storage, append_and_read);
    SUITE_ADD_TEST(storage, reopen_and_append);
    run_default_suite();
    return 0;
}
