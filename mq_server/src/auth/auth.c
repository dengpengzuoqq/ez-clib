#include "auth/auth.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#include <openssl/sha.h>

#define MAX_USERS 64
#define TOKEN_LEN 32
#define MAX_TOKENS 1024

typedef struct auth_user_s {
    char username[64];
    char password_hash[65];  // SHA-256 hex string
    char role[16];
} auth_user_t;

typedef struct auth_token_s {
    char token[TOKEN_LEN + 1];
    char username[64];
    time_t created;
    int valid;
} auth_token_t;

struct auth_s {
    auth_user_t users[MAX_USERS];
    int user_count;
    uint64_t token_counter;

    // Token store: track generated tokens for validation
    auth_token_t tokens[MAX_TOKENS];
    int token_count;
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
    auth_t* a = ez_calloc(1, sizeof(auth_t));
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

    uint64_t ts = (uint64_t)time(NULL);
    snprintf(token_out, token_len, "%016lx%016lx", a->token_counter++, ts);

    // Store token
    if (a->token_count < MAX_TOKENS) {
        auth_token_t* t = &a->tokens[a->token_count++];
        strncpy(t->token, token_out, TOKEN_LEN);
        t->created = time(NULL);
        t->valid = 1;
    } else {
        // Evict oldest slot
        int oldest_idx = 0;
        time_t oldest_time = a->tokens[0].created;
        for (int i = 1; i < MAX_TOKENS; i++) {
            if (a->tokens[i].created < oldest_time) {
                oldest_time = a->tokens[i].created;
                oldest_idx = i;
            }
        }
        auth_token_t* t = &a->tokens[oldest_idx];
        strncpy(t->token, token_out, TOKEN_LEN);
        t->created = time(NULL);
        t->valid = 1;
    }

    return 0;
}

int auth_validate_token(auth_t* a, const char* token) {
    if (!a || !token) return -1;
    if (strlen(token) != TOKEN_LEN) return -1;

    // Look up token in store
    for (int i = 0; i < a->token_count; i++) {
        if (a->tokens[i].valid && strcmp(a->tokens[i].token, token) == 0) {
            return 0;
        }
    }
    return -1;
}

void auth_destroy(auth_t* a) {
    if (a) ez_free(a);
}
