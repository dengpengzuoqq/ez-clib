#ifndef MQ_TLS_H
#define MQ_TLS_H

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

typedef struct ssl_st SSL;
typedef struct ssl_ctx_st SSL_CTX;

typedef struct tls_ctx_s tls_ctx_t;
typedef struct tls_session_s {
    SSL* ssl;
    int fd;
    void* ssl_ctx;
} tls_session_t;

tls_ctx_t* tls_ctx_create(const char* cert_file, const char* key_file);
void tls_ctx_destroy(tls_ctx_t* ctx);

tls_session_t* tls_accept(tls_ctx_t* ctx, int fd);
int tls_read(tls_session_t* tls, uint8_t* buf, size_t len, ssize_t* nread);
int tls_write(tls_session_t* tls, const uint8_t* buf, size_t len, ssize_t* nwritten);
void tls_close(tls_session_t* tls);

#endif // MQ_TLS_H
