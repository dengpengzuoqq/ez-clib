#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/session.h"

TEST(session, create_destroy) {
    session_t* s = session_create(10);
    ASSERT_EQ(s != NULL, 1);
    ASSERT_EQ(s->fd, 10);
    ASSERT_EQ(s->role, ROLE_NONE);
    ASSERT_EQ(s->symbol_count, 0);
    session_destroy(s);
}

TEST(session, symbols) {
    session_t* s = session_create(10);

    ASSERT_EQ(session_add_symbol(s, "AAPL"), 0);
    ASSERT_EQ(s->symbol_count, 1);
    ASSERT_EQ(session_has_symbol(s, "AAPL"), 1);
    ASSERT_EQ(session_has_symbol(s, "TSLA"), 0);

    ASSERT_EQ(session_add_symbol(s, "TSLA"), 0);
    ASSERT_EQ(s->symbol_count, 2);
    ASSERT_EQ(session_has_symbol(s, "TSLA"), 1);

    // duplicate add
    ASSERT_EQ(session_add_symbol(s, "AAPL"), 0);
    ASSERT_EQ(s->symbol_count, 2);

    // remove
    ASSERT_EQ(session_remove_symbol(s, "AAPL"), 0);
    ASSERT_EQ(s->symbol_count, 1);
    ASSERT_EQ(session_has_symbol(s, "AAPL"), 0);

    session_destroy(s);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(session, create_destroy);
    SUITE_ADD_TEST(session, symbols);
    run_default_suite();
    return 0;
}
