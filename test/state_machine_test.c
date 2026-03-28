#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/state_machine.h"

TEST(sm, transitions) {
    // INIT + AUTH_SUCCESS → AUTH
    ASSERT_EQ(sm_transition(STATE_INIT, EVT_AUTH_SUCCESS), STATE_AUTH);
    // INIT + AUTH_FAIL → CLOSED
    ASSERT_EQ(sm_transition(STATE_INIT, EVT_AUTH_FAIL), STATE_CLOSED);
    // AUTH + SUBSCRIBE → SUBSCRIBED
    ASSERT_EQ(sm_transition(STATE_AUTH, EVT_SUBSCRIBE), STATE_SUBSCRIBED);
    // AUTH + DISCONNECT → CLOSED
    ASSERT_EQ(sm_transition(STATE_AUTH, EVT_DISCONNECT), STATE_CLOSED);
    // SUBSCRIBED + SUBSCRIBE → SUBSCRIBED
    ASSERT_EQ(sm_transition(STATE_SUBSCRIBED, EVT_SUBSCRIBE), STATE_SUBSCRIBED);
    // SUBSCRIBED + UNSUBSCRIBE_ALL → AUTH
    ASSERT_EQ(sm_transition(STATE_SUBSCRIBED, EVT_UNSUBSCRIBE_ALL), STATE_AUTH);
    // SUBSCRIBED + DISCONNECT → CLOSED
    ASSERT_EQ(sm_transition(STATE_SUBSCRIBED, EVT_DISCONNECT), STATE_CLOSED);
}

TEST(sm, invalid) {
    // Invalid transitions should return current state
    ASSERT_EQ(sm_transition(STATE_INIT, EVT_SUBSCRIBE), STATE_INIT);
    ASSERT_EQ(sm_transition(STATE_AUTH, EVT_AUTH_SUCCESS), STATE_AUTH);
    ASSERT_EQ(sm_transition(STATE_CLOSED, EVT_AUTH_SUCCESS), STATE_CLOSED);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(sm, transitions);
    SUITE_ADD_TEST(sm, invalid);
    run_default_suite();
    return 0;
}
