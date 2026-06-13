#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "auth/auth.h"

TEST(auth, verify) {
    auth_t* a = auth_create();
    ASSERT_EQ(a != NULL, 1);

    // Load users from config file with pre-computed SHA-256 hashes
    // echo -n "consumer_pass" | sha256sum = 7180ff4df40bd8419545ed0b1cb88b8b5f8403fbf0ef4a123c3367c512a7abe1
    // echo -n "producer_pass" | sha256sum = a83b8a43534cd0eca3f62c1435788f61c2af9f31a017fe066ba83b1a28765410
    const char* path = "/tmp/test_auth_users.conf";
    FILE* fp = fopen(path, "w");
    ASSERT_EQ(fp != NULL, 1);
    fprintf(fp, "user1:7180ff4df40bd8419545ed0b1cb88b8b5f8403fbf0ef4a123c3367c512a7abe1:consumer\n");
    fprintf(fp, "user2:a83b8a43534cd0eca3f62c1435788f61c2af9f31a017fe066ba83b1a28765410:producer\n");
    fclose(fp);

    ASSERT_EQ(auth_load_users(a, path), 0);

    // Verify correct credentials
    ASSERT_EQ(auth_verify(a, "user1", "consumer_pass", "consumer"), 0);
    ASSERT_EQ(auth_verify(a, "user2", "producer_pass", "producer"), 0);
    // Wrong password
    ASSERT_EQ(auth_verify(a, "user1", "wrong", "consumer"), -1);
    // Wrong role
    ASSERT_EQ(auth_verify(a, "user1", "consumer_pass", "producer"), -1);
    // Unknown user
    ASSERT_EQ(auth_verify(a, "nobody", "consumer_pass", "consumer"), -1);

    unlink(path);
    auth_destroy(a);
}

TEST(auth, token) {
    auth_t* a = auth_create();
    ASSERT_EQ(a != NULL, 1);

    // Generate token
    char token1[65];
    ASSERT_EQ(auth_generate_token(a, token1, sizeof(token1)), 0);
    ASSERT_EQ(strlen(token1), 32);

    // Validate generated token
    ASSERT_EQ(auth_validate_token(a, token1), 0);

    // Generate second token
    char token2[65];
    ASSERT_EQ(auth_generate_token(a, token2, sizeof(token2)), 0);
    ASSERT_EQ(auth_validate_token(a, token2), 0);

    // Tokens should be different
    ASSERT_EQ(strcmp(token1, token2) != 0, 1);

    // Invalid token should fail
    ASSERT_EQ(auth_validate_token(a, "00000000000000000000000000000000"), -1);
    ASSERT_EQ(auth_validate_token(a, "tooshort"), -1);

    auth_destroy(a);
}

TEST(auth, token_tracking) {
    auth_t* a = auth_create();

    // Generate and validate 10 tokens
    char tokens[10][65];
    for (int i = 0; i < 10; i++) {
        ASSERT_EQ(auth_generate_token(a, tokens[i], sizeof(tokens[i])), 0);
    }

    // All should be valid
    for (int i = 0; i < 10; i++) {
        ASSERT_EQ(auth_validate_token(a, tokens[i]), 0);
    }

    auth_destroy(a);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(auth, verify);
    SUITE_ADD_TEST(auth, token);
    SUITE_ADD_TEST(auth, token_tracking);
    run_default_suite();
    return 0;
}
