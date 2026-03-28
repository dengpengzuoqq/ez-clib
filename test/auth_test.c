#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "auth/auth.h"

TEST(auth, verify) {
    auth_t* a = auth_create();
    ASSERT_EQ(a != NULL, 1);

    // Create test user config file
    const char* config_path = "/tmp/test_auth.conf";
    FILE* fp = fopen(config_path, "w");
    fprintf(fp, "testuser:ef92b778bafe771e89245b89ecbc08a44a4e166c06659911881f383d4473e94f:consumer\n");
    fclose(fp);

    ASSERT_EQ(auth_load_users(a, config_path), 0);
    ASSERT_EQ(auth_verify(a, "testuser", "password123", "consumer"), 0);
    ASSERT_EQ(auth_verify(a, "testuser", "wrongpass", "consumer"), -1);
    ASSERT_EQ(auth_verify(a, "testuser", "password123", "producer"), -1);

    auth_destroy(a);
    unlink(config_path);
}

TEST(auth, token) {
    auth_t* a = auth_create();
    char token[64];
    ASSERT_EQ(auth_generate_token(a, token, sizeof(token)), 0);
    ASSERT_EQ(strlen(token), 32);
    ASSERT_EQ(auth_validate_token(a, token), 0);
    auth_destroy(a);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(auth, verify);
    SUITE_ADD_TEST(auth, token);
    run_default_suite();
    return 0;
}
