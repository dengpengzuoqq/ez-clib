#ifndef MQ_SERVER_H
#define MQ_SERVER_H

#include <stdint.h>

typedef struct server_config_s {
    char* bind_addr;
    int port;
    int worker_count;
    char* cert_file;
    char* key_file;
    char* auth_config;
    char* data_dir;
    char* wal_path;
    char* index_path;
    int batch_window_ms;
} server_config_t;

typedef struct server_s server_t;

server_t* server_create(server_config_t* config);
int server_start(server_t* svr);
void server_stop(server_t* svr);
void server_destroy(server_t* svr);

#endif // MQ_SERVER_H
