#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/wal.h"

TEST(wal, append_and_replay) {
    const char* path = "/tmp/test_wal.log";
    wal_t* wal = wal_open(path);
    ASSERT_EQ(wal != NULL, 1);

    // write 3 entries
    wal_entry_t e1 = {1000, 1, 1024, "AAPL"};
    wal_entry_t e2 = {1000, 2, 2048, "AAPL"};
    wal_entry_t e3 = {2000, 1, 4096, "TSLA"};
    ASSERT_EQ(wal_append(wal, &e1), 0);
    ASSERT_EQ(wal_append(wal, &e2), 0);
    ASSERT_EQ(wal_append(wal, &e3), 0);
    wal_close(wal);

    // replay
    wal_t* wal2 = wal_open(path);
    wal_entry_t entries[4];
    int count = wal_replay(wal2, entries, 4);
    ASSERT_EQ(count, 3);
    ASSERT_EQ(entries[0].offset, 1024);
    ASSERT_EQ(entries[1].offset, 2048);
    ASSERT_EQ(entries[2].offset, 4096);
    ASSERT_EQ(strcmp(entries[0].symbol, "AAPL"), 0);
    ASSERT_EQ(strcmp(entries[2].symbol, "TSLA"), 0);
    wal_close(wal2);

    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(wal, append_and_replay);
    run_default_suite();
    return 0;
}
