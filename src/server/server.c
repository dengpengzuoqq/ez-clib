#include "server/server.h"
#include "server/protocol.h"
#include "server/session.h"
#include "server/state_machine.h"
#include "server/pipeline.h"
#include "server/tls.h"
#include "storage/storage.h"
#include "storage/wal.h"
#include "storage/index.h"
#include "mq/mq.h"
#include "auth/auth.h"
#include "ez_net.h"
#include "ez_event.h"
#include "ez_log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#define MAX_CLIENTS 1024

struct server_s {
    server_config_t config;
    int listen_fd;
    tls_ctx_t* tls_ctx;
    auth_t* auth;
    mq_t* mq;
    storage_t* storage;
    wal_t* wal;
    index_t* index;

    // Worker threads
    int worker_count;
    pthread_t* workers;
    int next_worker;

    // Sessions
    session_t* sessions[MAX_CLIENTS];
    int session_count;
};

static void accept_handler(ez_event_loop_t* el, int fd, void* data, int mask);

server_t* server_create(server_config_t* config) {
    server_t* svr = calloc(1, sizeof(server_t));
    if (!svr) return NULL;

    memcpy(&svr->config, config, sizeof(server_config_t));
    svr->worker_count = config->worker_count > 0 ? config->worker_count : 4;

    // Initialize auth
    if (config->auth_config) {
        svr->auth = auth_create();
        auth_load_users(svr->auth, config->auth_config);
    }

    // Initialize MQ
    svr->mq = mq_create(config->batch_window_ms > 0 ? config->batch_window_ms : 10);

    // Initialize storage
    if (config->data_dir) {
        char data_path[512];
        snprintf(data_path, sizeof(data_path), "%s/messages.data", config->data_dir);
        svr->storage = storage_open(data_path);
    }
    if (config->wal_path) {
        svr->wal = wal_open(config->wal_path);
    }
    if (config->index_path) {
        svr->index = index_open(config->index_path);
    }

    // Initialize TLS
    if (config->cert_file && config->key_file) {
        svr->tls_ctx = tls_ctx_create(config->cert_file, config->key_file);
    }

    return svr;
}

int server_start(server_t* svr) {
    if (!svr) return -1;

    // Create listen socket
    svr->listen_fd = ez_net_tcp_server(svr->config.port, svr->config.bind_addr, 1024);
    if (svr->listen_fd < 0) {
        log_error("Failed to create listen socket");
        return -1;
    }

    log_info("Server started on port %d", svr->config.port);

    // Create event loop
    ez_event_loop_t* el = ez_create_event_loop(1024);
    if (!el) {
        close(svr->listen_fd);
        return -1;
    }

    // Register accept handler
    ez_create_file_event(el, svr->listen_fd, AE_READABLE, accept_handler, svr);

    // Start event loop
    ez_run_event_loop(el);
    ez_delete_event_loop(el);

    return 0;
}

void server_stop(server_t* svr) {
    if (svr && svr->listen_fd >= 0) {
        close(svr->listen_fd);
        svr->listen_fd = -1;
    }
}

void server_destroy(server_t* svr) {
    if (!svr) return;

    server_stop(svr);

    if (svr->tls_ctx) tls_ctx_destroy(svr->tls_ctx);
    if (svr->auth) auth_destroy(svr->auth);
    if (svr->mq) mq_destroy(svr->mq);
    if (svr->storage) storage_close(svr->storage);
    if (svr->wal) wal_close(svr->wal);
    if (svr->index) index_close(svr->index);

    free(svr);
}

static void accept_handler(ez_event_loop_t* el, int fd, void* data, int mask) {
    server_t* svr = (server_t*)data;
    (void)el;
    (void)mask;

    char cip[64];
    int cport;
    int cfd = ez_net_tcp_accept2(fd, cip, sizeof(cip), &cport);
    if (cfd < 0) return;

    log_info("Accepted connection from %s:%d", cip, cport);

    // Create session
    session_t* sess = session_create(cfd);
    if (!sess) {
        close(cfd);
        return;
    }

    // Add to sessions
    if (svr->session_count < MAX_CLIENTS) {
        svr->sessions[svr->session_count++] = sess;
    }
}
