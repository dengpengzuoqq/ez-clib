#include "client/tls_client.h"

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <unistd.h>

#include "ez_malloc.h"

tls_session_t* tls_client_connect(const char* ca_file, const char* cert_file, const char* key_file, int fd) {
    SSL_library_init();
    SSL_load_error_strings();

    const SSL_METHOD* method = TLS_client_method();
    SSL_CTX* ssl_ctx = SSL_CTX_new(method);
    if (!ssl_ctx) return NULL;

    // Load CA certificate for server verification
    if (ca_file && ca_file[0] != '\0') {
        if (SSL_CTX_load_verify_locations(ssl_ctx, ca_file, NULL) != 1) {
            SSL_CTX_free(ssl_ctx);
            return NULL;
        }
        SSL_CTX_set_verify(ssl_ctx, SSL_VERIFY_PEER, NULL);
    }

    // Load client certificate (optional)
    if (cert_file && cert_file[0] != '\0') {
        if (SSL_CTX_use_certificate_file(ssl_ctx, cert_file, SSL_FILETYPE_PEM) != 1) {
            SSL_CTX_free(ssl_ctx);
            return NULL;
        }
    }

    // Load client private key (optional)
    if (key_file && key_file[0] != '\0') {
        if (SSL_CTX_use_PrivateKey_file(ssl_ctx, key_file, SSL_FILETYPE_PEM) != 1) {
            SSL_CTX_free(ssl_ctx);
            return NULL;
        }
    }

    SSL* ssl = SSL_new(ssl_ctx);
    SSL_set_fd(ssl, fd);

    int ret = SSL_connect(ssl);
    if (ret != 1) {
        SSL_free(ssl);
        SSL_CTX_free(ssl_ctx);
        return NULL;
    }

    tls_session_t* session = ez_malloc(sizeof(tls_session_t));
    session->ssl = ssl;
    session->fd = fd;
    session->ssl_ctx = ssl_ctx;

    return session;
}
