#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/index.h"
#include "storage/wal.h"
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

    msg_id_t id1 = {1000, 1};
    msg_id_t id2 = {1000, 2};
    msg_id_t id3 = {2000, 1};

    index_add(idx1, "GOOG", &id1, 1234);
    index_add(idx1, "AAPL", &id2, 5678);
    index_add(idx1, "TSLA", &id3, 9999);
    index_flush(idx1);
    index_close(idx1);

    // reopen and verify all entries loaded
    index_t* idx2 = index_open(path);
    ASSERT_EQ(idx2 != NULL, 1);

    int64_t offset = 0;
    ASSERT_EQ(index_lookup(idx2, "GOOG", &id1, &offset), 0);
    ASSERT_EQ(offset, 1234);

    ASSERT_EQ(index_lookup(idx2, "AAPL", &id2, &offset), 0);
    ASSERT_EQ(offset, 5678);

    ASSERT_EQ(index_lookup(idx2, "TSLA", &id3, &offset), 0);
    ASSERT_EQ(offset, 9999);

    index_close(idx2);
    unlink(path);
}

TEST(index, recover_from_wal) {
    const char* idx_path = "/tmp/test_index3.dat";
    const char* wal_path = "/tmp/test_index3.wal";

    // step 1: write entries to WAL manually
    wal_t* wal = wal_open(wal_path);
    ASSERT_EQ(wal != NULL, 1);

    wal_entry_t e1 = {1000, 1, 100, "AAPL"};
    wal_entry_t e2 = {1000, 2, 200, "AAPL"};
    wal_entry_t e3 = {2000, 1, 300, "TSLA"};
    wal_entry_t e4 = {3000, 1, 400, "GOOG"};

    ASSERT_EQ(wal_append(wal, &e1), 0);
    ASSERT_EQ(wal_append(wal, &e2), 0);
    ASSERT_EQ(wal_append(wal, &e3), 0);
    ASSERT_EQ(wal_append(wal, &e4), 0);
    wal_close(wal);

    // step 2: open empty index and recover from WAL
    index_t* idx = index_open(idx_path);
    ASSERT_EQ(idx != NULL, 1);

    int count = index_recover_from_wal(idx, wal_path);
    ASSERT_EQ(count, 4);

    // verify recovered entries
    int64_t offset = 0;
    msg_id_t id1 = {1000, 1};
    msg_id_t id2 = {1000, 2};
    msg_id_t id3 = {2000, 1};
    msg_id_t id4 = {3000, 1};

    ASSERT_EQ(index_lookup(idx, "AAPL", &id1, &offset), 0);
    ASSERT_EQ(offset, 100);
    ASSERT_EQ(index_lookup(idx, "AAPL", &id2, &offset), 0);
    ASSERT_EQ(offset, 200);
    ASSERT_EQ(index_lookup(idx, "TSLA", &id3, &offset), 0);
    ASSERT_EQ(offset, 300);
    ASSERT_EQ(index_lookup(idx, "GOOG", &id4, &offset), 0);
    ASSERT_EQ(offset, 400);

    index_close(idx);
    unlink(idx_path);
    unlink(wal_path);
}

TEST(index, update_existing) {
    const char* path = "/tmp/test_index4.dat";
    index_t* idx = index_open(path);
    ASSERT_EQ(idx != NULL, 1);

    msg_id_t id = {1000, 1};
    ASSERT_EQ(index_add(idx, "AAPL", &id, 100), 0);

    // update same key with new offset
    ASSERT_EQ(index_add(idx, "AAPL", &id, 999), 0);

    int64_t offset = 0;
    ASSERT_EQ(index_lookup(idx, "AAPL", &id, &offset), 0);
    ASSERT_EQ(offset, 999);

    index_close(idx);
    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(index, add_and_lookup);
    SUITE_ADD_TEST(index, persist_and_reload);
    SUITE_ADD_TEST(index, recover_from_wal);
    SUITE_ADD_TEST(index, update_existing);
    run_default_suite();
    return 0;
}
