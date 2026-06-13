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
#include "proto/messages.pb-c.h"
#include "ez_net.h"
#include "ez_event.h"
#include "ez_log.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>

#define MAX_CLIENTS 1024
#define READ_BUF_SIZE 65536
#define HEARTBEAT_INTERVAL_MS 30000

// ---------- worker thread ----------

typedef struct worker_s {
    pthread_t thread;
    ez_event_loop_t* el;
    int idx;
    server_t* svr;
} worker_t;

// ---------- client context (per-connection) ----------

typedef struct client_ctx_s {
    server_t* svr;
    session_t* session;
    tls_session_t* tls;
    worker_t* worker;
} client_ctx_t;

// ---------- server ----------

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
    worker_t* workers;
    int worker_count;
    int next_worker;

    // Sessions
    session_t* sessions[MAX_CLIENTS];
    int session_count;

    // Running flag
    volatile int running;

    // Main event loop
    ez_event_loop_t* main_el;
};

// ---------- forward declarations ----------

static void accept_handler(ez_event_loop_t* el, int fd, void* data, int mask);
static void read_handler(ez_event_loop_t* el, int fd, void* data, int mask);
static int heartbeat_timer(ez_event_loop_t* el, int64_t timeId, void* clientData);
static void* worker_thread(void* arg);
static void handle_packet(server_t* svr, session_t* sess, int pkt_type,
                          const uint8_t* body, size_t body_len);
static void handle_auth(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len);
static void handle_subscribe(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len);
static void handle_unsubscribe(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len);
static void handle_data_write(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len);
static void handle_heartbeat(server_t* svr, session_t* sess);
static void send_response(session_t* sess, int pkt_type, const uint8_t* body, size_t body_len);
static void send_data_push(server_t* svr, session_t* sess);
static void client_disconnect(server_t* svr, client_ctx_t* ctx);
static void remove_session(server_t* svr, session_t* sess);

// ---------- create / destroy ----------

server_t* server_create(server_config_t* config) {
    server_t* svr = ez_calloc(1, sizeof(server_t));
    if (!svr) return NULL;

    memcpy(&svr->config, config, sizeof(server_config_t));
    svr->worker_count = config->worker_count > 0 ? config->worker_count : 4;
    svr->running = 0;
    svr->listen_fd = -1;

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
        // recover index from WAL if both exist
        if (svr->index && config->wal_path) {
            index_recover_from_wal(svr->index, config->wal_path);
        }
    }

    // Initialize TLS
    if (config->cert_file && config->key_file) {
        svr->tls_ctx = tls_ctx_create(config->cert_file, config->key_file);
    }

    return svr;
}

int server_start(server_t* svr) {
    if (!svr) return -1;

    svr->running = 1;

    // Create listen socket
    svr->listen_fd = ez_net_tcp_server(svr->config.port, svr->config.bind_addr, 1024);
    if (svr->listen_fd < 0) {
        log_error("Failed to create listen socket");
        return -1;
    }
    ez_net_set_non_block(svr->listen_fd);

    log_info("Server started on port %d with %d workers", svr->config.port, svr->worker_count);

    // Create worker threads
    svr->workers = ez_calloc(svr->worker_count, sizeof(worker_t));
    if (!svr->workers) {
        close(svr->listen_fd);
        return -1;
    }

    for (int i = 0; i < svr->worker_count; i++) {
        svr->workers[i].svr = svr;
        svr->workers[i].idx = i;
        svr->workers[i].el = ez_create_event_loop(1024);
        if (!svr->workers[i].el) {
            log_error("Failed to create worker event loop %d", i);
            server_stop(svr);
            return -1;
        }
        pthread_create(&svr->workers[i].thread, NULL, worker_thread, &svr->workers[i]);
    }

    // Main thread event loop (accept only)
    svr->main_el = ez_create_event_loop(64);
    if (!svr->main_el) {
        server_stop(svr);
        return -1;
    }

    ez_create_file_event(svr->main_el, svr->listen_fd, AE_READABLE, accept_handler, svr);

    ez_run_event_loop(svr->main_el);
    ez_delete_event_loop(svr->main_el);
    svr->main_el = NULL;

    return 0;
}

void server_stop(server_t* svr) {
    if (!svr) return;
    svr->running = 0;

    if (svr->main_el) {
        ez_stop_event_loop(svr->main_el);
    }

    // Stop worker event loops
    for (int i = 0; i < svr->worker_count; i++) {
        if (svr->workers && svr->workers[i].el) {
            ez_stop_event_loop(svr->workers[i].el);
        }
    }

    // Wait for workers to finish
    for (int i = 0; i < svr->worker_count; i++) {
        if (svr->workers) {
            pthread_join(svr->workers[i].thread, NULL);
        }
    }

    // Close all sessions
    for (int i = 0; i < svr->session_count; i++) {
        if (svr->sessions[i]) {
            close(svr->sessions[i]->fd);
            session_destroy(svr->sessions[i]);
            svr->sessions[i] = NULL;
        }
    }
    svr->session_count = 0;

    if (svr->listen_fd >= 0) {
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
    if (svr->workers) ez_free(svr->workers);

    ez_free(svr);
}

// ---------- worker thread ----------

static void* worker_thread(void* arg) {
    worker_t* w = (worker_t*)arg;
    ez_run_event_loop(w->el);
    ez_delete_event_loop(w->el);
    w->el = NULL;
    return NULL;
}

// ---------- accept handler (main thread) ----------

static void accept_handler(ez_event_loop_t* el, int fd, void* data, int mask) {
    server_t* svr = (server_t*)data;
    (void)el;
    (void)mask;

    while (1) {
        char cip[64];
        int cport;
        int cfd = ez_net_tcp_accept2(fd, cip, sizeof(cip), &cport);
        if (cfd < 0) break;

        ez_net_set_non_block(cfd);
        ez_net_tcp_enable_nodelay(cfd);

        log_info("Accepted connection from %s:%d fd=%d", cip, cport, cfd);

        // Create session
        session_t* sess = session_create(cfd);
        if (!sess) {
            close(cfd);
            continue;
        }

        // Create client context
        client_ctx_t* ctx = ez_calloc(1, sizeof(client_ctx_t));
        ctx->svr = svr;
        ctx->session = sess;
        ctx->worker = NULL;

        // TLS accept
        if (svr->tls_ctx) {
            ctx->tls = tls_accept(svr->tls_ctx, cfd);
            if (!ctx->tls) {
                log_error("TLS accept failed for fd=%d", cfd);
                session_destroy(sess);
                ez_free(ctx);
                close(cfd);
                continue;
            }
            sess->tls = ctx->tls;
        }

        // Register in sessions array
        if (svr->session_count < MAX_CLIENTS) {
            svr->sessions[svr->session_count++] = sess;
        } else {
            log_error("Too many clients");
            if (ctx->tls) tls_close(ctx->tls);
            else close(cfd);
            session_destroy(sess);
            ez_free(ctx);
            continue;
        }

        // Round-robin dispatch to worker
        int wi = svr->next_worker % svr->worker_count;
        svr->next_worker++;
        ctx->worker = &svr->workers[wi];

        // Register read handler on worker's event loop
        ez_create_file_event(ctx->worker->el, cfd, AE_READABLE, read_handler, ctx);

        // Heartbeat timer
        ez_create_time_event(ctx->worker->el, HEARTBEAT_INTERVAL_MS,
                             heartbeat_timer, ctx);
    }
}

// ---------- read handler (worker thread) ----------

static void read_handler(ez_event_loop_t* el, int fd, void* data, int mask) {
    client_ctx_t* ctx = (client_ctx_t*)data;
    server_t* svr = ctx->svr;
    session_t* sess = ctx->session;
    (void)el;
    (void)mask;

    if (!svr->running) {
        client_disconnect(svr, ctx);
        return;
    }

    // Read data into session buffer
    uint8_t tmp[READ_BUF_SIZE];
    ssize_t nread = 0;

    if (ctx->tls) {
        tls_read(ctx->tls, tmp, sizeof(tmp), &nread);
        if (nread < 0) {
            client_disconnect(svr, ctx);
            return;
        }
    } else {
        ssize_t nb;
        int ret = ez_net_read(fd, (char*)tmp, sizeof(tmp), &nb);
        if (ret == ANET_ERR || ret == ANET_CLOSE) {
            client_disconnect(svr, ctx);
            return;
        }
        nread = nb;
    }

    if (nread == 0) return;

    // Append to session read buffer
    if (bytebuf_writeable_size(sess->read_buf) < (size_t)nread) {
        bytebuf_resize(sess->read_buf, sess->read_buf->cap + nread + 4096);
    }
    memcpy(bytebuf_writer_pos(sess->read_buf), tmp, nread);
    sess->read_buf->w += nread;

    // Try to decode frames from buffer
    while (bytebuf_is_readable(sess->read_buf)) {
        uint32_t consumed = 0;
        uint8_t* frame_data = NULL;
        uint32_t frame_len = 0;

        int ret = frame_decode(bytebuf_reader_pos(sess->read_buf),
                               bytebuf_readable_size(sess->read_buf),
                               &consumed, &frame_data, &frame_len);

        if (ret == -1) {
            // Invalid frame, disconnect
            log_error("Invalid frame from fd=%d, disconnecting", fd);
            client_disconnect(svr, ctx);
            return;
        }

        if (ret == 0) {
            // Need more data
            break;
        }

        // Frame decoded, advance reader
        sess->read_buf->r += consumed;

        // Pipeline decode: frame → xz → protobuf
        int pkt_type = 0;
        uint8_t body[65536];
        size_t body_len = sizeof(body);

        if (pipeline_decode(frame_data, frame_len, &pkt_type, body, &body_len) != 0) {
            log_error("Pipeline decode failed from fd=%d", fd);
            client_disconnect(svr, ctx);
            return;
        }

        // Dispatch packet
        handle_packet(svr, sess, pkt_type, body, body_len);
    }

    // Compact buffer
    if (sess->read_buf->r > 0 && sess->read_buf->r == sess->read_buf->w) {
        bytebuf_reset(sess->read_buf);
    } else if (sess->read_buf->r > 0) {
        size_t readable = bytebuf_readable_size(sess->read_buf);
        memmove(sess->read_buf->data, bytebuf_reader_pos(sess->read_buf), readable);
        sess->read_buf->r = 0;
        sess->read_buf->w = readable;
    }
}

// ---------- packet dispatcher ----------

static void handle_packet(server_t* svr, session_t* sess, int pkt_type,
                          const uint8_t* body, size_t body_len) {
    switch (pkt_type) {
        case PKT_AUTH_REQ:
            handle_auth(svr, sess, body, body_len);
            break;
        case PKT_SUB_REQ:
            handle_subscribe(svr, sess, body, body_len);
            break;
        case PKT_UNSUB_REQ:
            handle_unsubscribe(svr, sess, body, body_len);
            break;
        case PKT_DATA_WRITE:
            handle_data_write(svr, sess, body, body_len);
            break;
        case PKT_HEARTBEAT:
            handle_heartbeat(svr, sess);
            break;
        default:
            log_error("Unknown packet type %d from fd=%d", pkt_type, sess->fd);
            break;
    }
}

// ---------- AUTH handler ----------

static void handle_auth(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len) {
    if (sess->state != STATE_INIT) {
        log_error("AUTH_REQ in wrong state %s from fd=%d",
                  sm_state_name(sess->state), sess->fd);
        return;
    }

    Mq__AuthRequest* req = mq__auth_request__unpack(NULL, body_len, body);
    if (!req) {
        log_error("Failed to unpack AuthRequest from fd=%d", sess->fd);
        return;
    }

    Mq__AuthResponse resp = MQ__AUTH_RESPONSE__INIT;
    char token[65] = {0};

    if (svr->auth && auth_verify(svr->auth, req->username, req->password, req->role) == 0) {
        // Auth success
        auth_generate_token(svr->auth, token, sizeof(token));
        session_set_token(sess, token);

        if (strcmp(req->role, "producer") == 0) {
            session_set_role(sess, ROLE_PRODUCER);
            sess->state = STATE_PRODUCING;
        } else {
            session_set_role(sess, ROLE_CONSUMER);
            sess->state = sm_transition(sess->state, EVT_AUTH_SUCCESS);
        }

        resp.success = 1;
        resp.token = token;
        log_info("Auth success: user=%s role=%s fd=%d",
                 req->username, req->role, sess->fd);
    } else {
        // Auth fail
        sess->state = sm_transition(sess->state, EVT_AUTH_FAIL);
        resp.success = 0;
        resp.error = "Invalid credentials or role";
        log_warn("Auth failed: user=%s role=%s fd=%d",
                 req->username, req->role, sess->fd);
    }

    size_t resp_size = mq__auth_response__get_packed_size(&resp);
    uint8_t resp_buf[1024];
    mq__auth_response__pack(&resp, resp_buf);
    send_response(sess, PKT_AUTH_RESP, resp_buf, resp_size);

    mq__auth_request__free_unpacked(req, NULL);
}

// ---------- SUBSCRIBE handler ----------

static void handle_subscribe(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len) {
    if (sess->state != STATE_AUTH && sess->state != STATE_SUBSCRIBED && sess->state != STATE_CONSUMING) {
        log_error("SUB_REQ in wrong state %s from fd=%d",
                  sm_state_name(sess->state), sess->fd);
        return;
    }

    Mq__SubscribeRequest* req = mq__subscribe_request__unpack(NULL, body_len, body);
    if (!req) {
        log_error("Failed to unpack SubscribeRequest from fd=%d", sess->fd);
        return;
    }

    // Set last_msg_id if provided
    if (req->last_msg_id) {
        sess->last_msg_id.timestamp = req->last_msg_id->timestamp;
        sess->last_msg_id.sequence = req->last_msg_id->sequence;
    }

    // Add symbols to session and MQ
    const char* symbols[64];
    int sym_count = 0;
    for (int i = 0; i < req->n_symbols && sym_count < 64; i++) {
        symbols[sym_count++] = req->symbols[i];
    }

    mq_subscribe(svr->mq, sess, &sess->last_msg_id, symbols, sym_count);

    sess->state = sm_transition(sess->state, EVT_SUBSCRIBE);

    Mq__SubscribeResponse resp = MQ__SUBSCRIBE_RESPONSE__INIT;
    resp.success = 1;
    size_t resp_size = mq__subscribe_response__get_packed_size(&resp);
    uint8_t resp_buf[256];
    mq__subscribe_response__pack(&resp, resp_buf);
    send_response(sess, PKT_SUB_RESP, resp_buf, resp_size);

    log_info("Subscribe: fd=%d symbols=%d state=%s", sess->fd, sym_count, sm_state_name(sess->state));

    // Try to push pending data immediately
    send_data_push(svr, sess);

    mq__subscribe_request__free_unpacked(req, NULL);
}

// ---------- UNSUBSCRIBE handler ----------

static void handle_unsubscribe(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len) {
    if (sess->state != STATE_SUBSCRIBED && sess->state != STATE_CONSUMING) {
        log_error("UNSUB_REQ in wrong state %s from fd=%d",
                  sm_state_name(sess->state), sess->fd);
        return;
    }

    Mq__UnsubscribeRequest* req = mq__unsubscribe_request__unpack(NULL, body_len, body);
    if (!req) return;

    const char* symbols[64];
    int sym_count = 0;
    for (int i = 0; i < req->n_symbols && sym_count < 64; i++) {
        symbols[sym_count++] = req->symbols[i];
    }
    mq_unsubscribe(svr->mq, sess, symbols, sym_count);

    // Send UnsubscribeResponse
    Mq__UnsubscribeResponse resp = MQ__UNSUBSCRIBE_RESPONSE__INIT;
    resp.success = 1;
    size_t resp_size = mq__unsubscribe_response__get_packed_size(&resp);
    uint8_t resp_buf[256];
    mq__unsubscribe_response__pack(&resp, resp_buf);
    send_response(sess, PKT_UNSUB_RESP, resp_buf, resp_size);

    if (sess->symbol_count == 0) {
        sess->state = sm_transition(sess->state, EVT_UNSUBSCRIBE_ALL);
    }

    log_info("Unsubscribe: fd=%d symbols=%d state=%s", sess->fd, sym_count, sm_state_name(sess->state));

    mq__unsubscribe_request__free_unpacked(req, NULL);
}

// ---------- DATA_WRITE handler ----------

static void handle_data_write(server_t* svr, session_t* sess, const uint8_t* body, size_t body_len) {
    if (sess->state != STATE_PRODUCING) {
        log_error("DATA_WRITE in wrong state %s from fd=%d",
                  sm_state_name(sess->state), sess->fd);
        return;
    }

    Mq__DataMessage* msg = mq__data_message__unpack(NULL, body_len, body);
    if (!msg) {
        log_error("Failed to unpack DataMessage from fd=%d", sess->fd);
        return;
    }

    // Write to storage
    msg_id_t id;
    int64_t offset = 0;
    int ret = storage_append(svr->storage, msg->payload.data, msg->payload.len, &id, &offset);
    if (ret != 0) {
        log_error("Storage append failed from fd=%d", sess->fd);
        mq__data_message__free_unpacked(msg, NULL);
        return;
    }

    // Update index + WAL for each symbol
    for (int i = 0; i < msg->n_symbols; i++) {
        if (svr->index) {
            index_add(svr->index, msg->symbols[i], &id, offset);
        }
        if (svr->wal) {
            wal_entry_t entry;
            entry.timestamp = id.timestamp;
            entry.sequence = id.sequence;
            entry.offset = offset;
            memset(entry.symbol, 0, 16);
            strncpy(entry.symbol, msg->symbols[i], 15);
            wal_append(svr->wal, &entry);
        }
    }

    // Publish to MQ
    const char* symbols[64];
    int sym_count = msg->n_symbols;
    if (sym_count > 64) sym_count = 64;
    for (int i = 0; i < sym_count; i++) {
        symbols[i] = msg->symbols[i];
    }
    mq_publish(svr->mq, &id, symbols, sym_count, msg->payload.data, msg->payload.len);

    // Push to all subscribed consumers
    for (int i = 0; i < svr->session_count; i++) {
        session_t* consumer = svr->sessions[i];
        if (consumer && consumer != sess && consumer->role == ROLE_CONSUMER &&
            (consumer->state == STATE_SUBSCRIBED || consumer->state == STATE_CONSUMING)) {
            send_data_push(svr, consumer);
        }
    }

    mq__data_message__free_unpacked(msg, NULL);
}

// ---------- HEARTBEAT handler ----------

static void handle_heartbeat(server_t* svr, session_t* sess) {
    Mq__Heartbeat hb = MQ__HEARTBEAT__INIT;
    hb.timestamp = sess->last_msg_id.timestamp > 0 ? sess->last_msg_id.timestamp : 0;

    size_t size = mq__heartbeat__get_packed_size(&hb);
    uint8_t buf[128];
    mq__heartbeat__pack(&hb, buf);
    send_response(sess, PKT_HEARTBEAT, buf, size);
}

// ---------- heartbeat timer ----------

static int heartbeat_timer(ez_event_loop_t* el, int64_t timeId, void* clientData) {
    (void)el;
    (void)timeId;
    client_ctx_t* ctx = (client_ctx_t*)clientData;
    if (!ctx || !ctx->svr || !ctx->svr->running) return AE_TIMER_END;

    session_t* sess = ctx->session;
    if (!sess || sess->state == STATE_CLOSED) return AE_TIMER_END;

    handle_heartbeat(ctx->svr, sess);
    return AE_TIMER_NEXT;
}

// ---------- send helpers ----------

static void send_response(session_t* sess, int pkt_type, const uint8_t* body, size_t body_len) {
    // Find client_ctx by session fd - we need to pass ctx through session
    // For now, use direct write (TLS-aware write would need ctx)
    // The write goes through the fd directly
    // TODO: 阻塞写限制 — 大包会阻塞 worker 线程，后续改为写事件队列异步发送
    uint8_t out[65536 + FRAME_HEADER_SIZE + 256];  // pipeline output buffer
    size_t out_len = sizeof(out);

    if (pipeline_encode(pkt_type, body, body_len, out, &out_len) != 0) {
        log_error("Pipeline encode failed for pkt_type=%d fd=%d", pkt_type, sess->fd);
        return;
    }

    ssize_t nw;
    if (sess->tls) {
        if (0 != tls_write(sess->tls, out, out_len, &nw)) {
            log_error("TLS write failed to fd=%d", sess->fd);
        }
    } else {
        if (0 != ez_net_write(sess->fd, (char*)out, out_len, &nw)) {
            log_error("Write failed to fd=%d", sess->fd);
        }
    }
}

static void send_data_push(server_t* svr, session_t* sess) {
    if (!svr->mq) return;

    // Poll batch of messages sorted by msg_id
    mq_batch_msg_t batch[MQ_MAX_BATCH];
    msg_id_t pushed_id;
    int count = mq_poll_batch(svr->mq, sess, batch, MQ_MAX_BATCH, &pushed_id);
    if (count <= 0) return;

    // Send each message as DATA_PUSH
    for (int i = 0; i < count; i++) {
        send_response(sess, PKT_DATA_PUSH, batch[i].data, batch[i].data_len);
    }
    sess->last_msg_id = pushed_id;
    sess->state = STATE_CONSUMING;
}

// ---------- client disconnect ----------

static void client_disconnect(server_t* svr, client_ctx_t* ctx) {
    if (!ctx) return;
    session_t* sess = ctx->session;
    if (!sess) { ez_free(ctx); return; }

    log_info("Client disconnect fd=%d state=%s", sess->fd, sm_state_name(sess->state));

    // Remove from event loop
    if (ctx->worker && ctx->worker->el) {
        ez_delete_file_event(ctx->worker->el, sess->fd, AE_READABLE);
        ez_delete_file_event(ctx->worker->el, sess->fd, AE_WRITABLE);
    }

    // Close TLS
    if (ctx->tls) {
        tls_close(ctx->tls);
    } else {
        close(sess->fd);
    }

    // Remove from server sessions
    remove_session(svr, sess);
    session_destroy(sess);
    ez_free(ctx);
}

// ---------- session lookup ----------

static void remove_session(server_t* svr, session_t* sess) {
    for (int i = 0; i < svr->session_count; i++) {
        if (svr->sessions[i] == sess) {
            svr->sessions[i] = svr->sessions[svr->session_count - 1];
            svr->sessions[svr->session_count - 1] = NULL;
            svr->session_count--;
            return;
        }
    }
}
