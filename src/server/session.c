#include "server/session.h"
#include "ez_malloc.h"
#include <string.h>

session_t* session_create(int fd) {
    session_t* s = ez_calloc(1, sizeof(session_t));
    if (!s) return NULL;
    s->fd = fd;
    s->role = ROLE_NONE;
    s->state = STATE_INIT;
    s->symbol_count = 0;
    s->max_symbols = 64;
    s->read_buf = new_bytebuf(8192);
    if (!s->read_buf) {
        ez_free(s);
        return NULL;
    }
    msg_id_zero(&s->last_msg_id);
    return s;
}

void session_destroy(session_t* s) {
    if (s) {
        if (s->read_buf) free_bytebuf(s->read_buf);
        ez_free(s);
    }
}

void session_set_role(session_t* s, role_t role) {
    if (s) s->role = role;
}

void session_set_token(session_t* s, const char* token) {
    if (s && token) {
        strncpy(s->token, token, sizeof(s->token) - 1);
    }
}

int session_add_symbol(session_t* s, const char* symbol) {
    if (!s || !symbol) return -1;
    if (s->symbol_count >= s->max_symbols) return -1;
    if (session_has_symbol(s, symbol)) return 0; // already subscribed

    strncpy(s->symbols[s->symbol_count], symbol, 15);
    s->symbols[s->symbol_count][15] = '\0';
    s->symbol_count++;
    return 0;
}

int session_remove_symbol(session_t* s, const char* symbol) {
    if (!s || !symbol) return -1;
    for (int i = 0; i < s->symbol_count; i++) {
        if (strcmp(s->symbols[i], symbol) == 0) {
            // shift remaining
            for (int j = i; j < s->symbol_count - 1; j++) {
                strcpy(s->symbols[j], s->symbols[j + 1]);
            }
            s->symbol_count--;
            return 0;
        }
    }
    return -1; // not found
}

int session_has_symbol(session_t* s, const char* symbol) {
    if (!s || !symbol) return 0;
    for (int i = 0; i < s->symbol_count; i++) {
        if (strcmp(s->symbols[i], symbol) == 0) return 1;
    }
    return 0;
}
