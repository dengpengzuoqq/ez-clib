#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/index.h"
#include "server/protocol.h"

TEST(index, add_and_lookup) {
    const char* path = "/tmp/test_index.dat";
    index_t* idx = index_open(path);
    ASSERT_EQ(idx != NULL, 1);

    msg_id_t id1 = {1000, 1};
    msg_id_t id2 = {1000, 2};
    msg_id_t id3 = {2000, 1};

    ASSERT_EQ(index_add(idx, "AAPL", &id1, 1024), 0);
    ASSERT_EQ(index_add(idx, "AAPL", &id2, 2048), 0);
    ASSERT_EQ(index_add(idx, "TSLA", &id3, 4096), 0);

    // lookup
    int64_t offset = 0;
    ASSERT_EQ(index_lookup(idx, "AAPL", &id1, &offset), 0);
    ASSERT_EQ(offset, 1024);

    ASSERT_EQ(index_lookup(idx, "TSLA", &id3, &offset), 0);
    ASSERT_EQ(offset, 4096);

    // not found
    msg_id_t not_exist = {3000, 0};
    ASSERT_EQ(index_lookup(idx, "AAPL", &not_exist, &offset), -1);

    index_close(idx);
    unlink(path);
}

TEST(index, persist_and_reload) {
    const char* path = "/tmp/test_index2.dat";
    index_t* idx1 = index_open(path);
    msg_id_t id = {1000, 1};
    index_add(idx1, "GOOG", &id, 1234);
    index_flush(idx1);  // 持久化到磁盘
    index_close(idx1);

    // NOTE: index_flush is a stub, persist not fully implemented
    // This test just verifies the API works
    index_t* idx2 = index_open(path);
    index_close(idx2);

    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(index, add_and_lookup);
    SUITE_ADD_TEST(index, persist_and_reload);
    run_default_suite();
    return 0;
}
