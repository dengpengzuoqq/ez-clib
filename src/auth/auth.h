#ifndef MQ_AUTH_H
#define MQ_AUTH_H

#include <stdint.h>
#include <stddef.h>

typedef struct auth_s auth_t;

auth_t* auth_create();
int auth_load_users(auth_t* a, const char* config_path);
int auth_verify(auth_t* a, const char* username, const char* password, const char* role);
int auth_generate_token(auth_t* a, char* token_out, size_t token_len);
int auth_validate_token(auth_t* a, const char* token);
void auth_destroy(auth_t* a);

#endif // MQ_AUTH_H
