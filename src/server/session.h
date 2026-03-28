#ifndef MQ_SESSION_H
#define MQ_SESSION_H

#include <stdint.h>
#include "proto/msg_id.h"
#include "server/state_machine.h"
#include "server/tls.h"
#include "ez_bytebuf.h"

typedef enum {
    ROLE_NONE = 0,
    ROLE_PRODUCER = 1,
    ROLE_CONSUMER = 2,
} role_t;

typedef struct session_s {
    int fd;
    role_t role;
    char token[64];
    session_state_t state;

    // consumer fields
    msg_id_t last_msg_id;      // last consumed msg_id
    char symbols[64][16];      // subscribed symbols
    int symbol_count;
    int max_symbols;

    // I/O buffer for partial frame reads
    bytebuf_t* read_buf;

    // TLS session (NULL if plain TCP)
    tls_session_t* tls;

    struct session_s* next;
} session_t;

session_t* session_create(int fd);
void session_destroy(session_t* s);
void session_set_role(session_t* s, role_t role);
void session_set_token(session_t* s, const char* token);
int session_add_symbol(session_t* s, const char* symbol);
int session_remove_symbol(session_t* s, const char* symbol);
int session_has_symbol(session_t* s, const char* symbol);

#endif // MQ_SESSION_H
