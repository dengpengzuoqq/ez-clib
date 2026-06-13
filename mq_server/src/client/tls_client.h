#ifndef MQ_TLS_CLIENT_H
#define MQ_TLS_CLIENT_H

#include "server/tls.h"

/**
 * TLS 客户端连接
 * @param ca_file   CA 证书路径（验证服务端，NULL=不验证）
 * @param cert_file 客户端证书（可为 NULL）
 * @param key_file  客户端私钥（可为 NULL）
 * @param fd        已建立的 TCP fd
 * @return tls_session_t* 成功返回会话，失败返回 NULL
 *
 * 返回的 session 可复用 tls_read/tls_write/tls_close
 */
tls_session_t* tls_client_connect(const char* ca_file, const char* cert_file, const char* key_file, int fd);

#endif  // MQ_TLS_CLIENT_H
