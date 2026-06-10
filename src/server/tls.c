#include "server/tls.h"
#include "ez_malloc.h"
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <string.h>
#include <unistd.h>

struct tls_ctx_s {
    SSL_CTX* ssl_ctx;
};

tls_ctx_t* tls_ctx_create(const char* cert_file, const char* key_file) {
    SSL_library_init();
    SSL_load_error_strings();

    const SSL_METHOD* method = TLS_server_method();
    SSL_CTX* ssl_ctx = SSL_CTX_new(method);
    if (!ssl_ctx) return NULL;

    if (SSL_CTX_use_certificate_file(ssl_ctx, cert_file, SSL_FILETYPE_PEM) != 1) {
        SSL_CTX_free(ssl_ctx);
        return NULL;
    }
    if (SSL_CTX_use_PrivateKey_file(ssl_ctx, key_file, SSL_FILETYPE_PEM) != 1) {
        SSL_CTX_free(ssl_ctx);
        return NULL;
    }

    tls_ctx_t* ctx = ez_malloc(sizeof(tls_ctx_t));
    ctx->ssl_ctx = ssl_ctx;
    return ctx;
}

void tls_ctx_destroy(tls_ctx_t* ctx) {
    if (ctx) {
        if (ctx->ssl_ctx) SSL_CTX_free(ctx->ssl_ctx);
        ez_free(ctx);
    }
}

tls_session_t* tls_accept(tls_ctx_t* ctx, int fd) {
    if (!ctx || fd < 0) return NULL;

    SSL* ssl = SSL_new(ctx->ssl_ctx);
    SSL_set_fd(ssl, fd);

    int ret = SSL_accept(ssl);
    if (ret != 1) {
        SSL_free(ssl);
        return NULL;
    }

    tls_session_t* session = ez_malloc(sizeof(tls_session_t));
    session->ssl = ssl;
    session->fd = fd;
    session->ssl_ctx = NULL;
    return session;
}

int tls_read(tls_session_t* tls, uint8_t* buf, size_t len, ssize_t* nread) {
    if (!tls || !buf || !nread) return -1;

    int ret = SSL_read(tls->ssl, buf, len);
    if (ret <= 0) {
        int err = SSL_get_error(tls->ssl, ret);
        if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
            *nread = 0;
            return 0; // need more data
        }
        return -1;
    }
    *nread = ret;
    return 0;
}

int tls_write(tls_session_t* tls, const uint8_t* buf, size_t len, ssize_t* nwritten) {
    if (!tls || !buf || !nwritten) return -1;

    int ret = SSL_write(tls->ssl, buf, len);
    if (ret <= 0) {
        return -1;
    }
    *nwritten = ret;
    return 0;
}

void tls_close(tls_session_t* tls) {
    if (tls) {
        if (tls->ssl) {
            SSL_shutdown(tls->ssl);
            SSL_free(tls->ssl);
        }
        if (tls->ssl_ctx) {
            SSL_CTX_free((SSL_CTX*)tls->ssl_ctx);
        }
        close(tls->fd);
        ez_free(tls);
    }
}
