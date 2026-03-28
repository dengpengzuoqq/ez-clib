#include "auth/auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#include <openssl/sha.h>

#define MAX_USERS 64
#define TOKEN_LEN 32

typedef struct auth_user_s {
    char username[64];
    char password_hash[65];  // SHA-256 hex string
    char role[16];
} auth_user_t;

struct auth_s {
    auth_user_t users[MAX_USERS];
    int user_count;
    uint64_t token_counter;
};

static void sha256_hex(const char* input, char* output) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256((unsigned char*)input, strlen(input), hash);
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++) {
        sprintf(output + (i * 2), "%02x", hash[i]);
    }
    output[64] = '\0';
}

auth_t* auth_create() {
    auth_t* a = calloc(1, sizeof(auth_t));
    return a;
}

int auth_load_users(auth_t* a, const char* config_path) {
    if (!a || !config_path) return -1;

    FILE* fp = fopen(config_path, "r");
    if (!fp) return -1;

    char line[256];
    while (fgets(line, sizeof(line), fp) && a->user_count < MAX_USERS) {
        char* username = strtok(line, ":");
        char* pass_hash = strtok(NULL, ":");
        char* role = strtok(NULL, ":\n");

        if (username && pass_hash && role) {
            strncpy(a->users[a->user_count].username, username, 63);
            strncpy(a->users[a->user_count].password_hash, pass_hash, 64);
            strncpy(a->users[a->user_count].role, role, 15);
            a->user_count++;
        }
    }
    fclose(fp);
    return 0;
}

int auth_verify(auth_t* a, const char* username, const char* password, const char* role) {
    if (!a || !username || !password || !role) return -1;

    char hash[65];
    sha256_hex(password, hash);

    for (int i = 0; i < a->user_count; i++) {
        if (strcmp(a->users[i].username, username) == 0 &&
            strcmp(a->users[i].password_hash, hash) == 0 &&
            strcmp(a->users[i].role, role) == 0) {
            return 0;
        }
    }
    return -1;
}

int auth_generate_token(auth_t* a, char* token_out, size_t token_len) {
    if (!a || !token_out || token_len < 33) return -1;

    // Simple token: hex of counter + timestamp
    uint64_t ts = (uint64_t)time(NULL);
    snprintf(token_out, token_len, "%016lx%016lx", a->token_counter++, ts);
    return 0;
}

int auth_validate_token(auth_t* a, const char* token) {
    if (!a || !token) return -1;
    // Simple validation: token should be 32 chars hex
    if (strlen(token) != 32) return -1;
    for (int i = 0; i < 32; i++) {
        if (!isxdigit(token[i])) return -1;
    }
    return 0;
}

void auth_destroy(auth_t* a) {
    if (a) free(a);
}
