#include "client/client.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

#include "client/tls_client.h"
#include "ez_bytebuf.h"
#include "ez_event.h"
#include "ez_log.h"
#include "ez_malloc.h"
#include "ez_net.h"
#include "ez_util.h"
#include "proto/messages.pb-c.h"
#include "proto/msg_id.h"
#include "server/pipeline.h"
#include "server/protocol.h"
#include "server/tls.h"

// ========== 内部常量 ==========

#define CLI_DEFAULT_HEARTBEAT_MS 90000
#define CLI_DEFAULT_RECONNECT_BASE 1000
#define CLI_DEFAULT_RECONNECT_MAX 30000
#define CLI_DEFAULT_BUF_SIZE 65536
#define CLI_DEFAULT_OFFLINE_MAX 100000
#define CLI_AUTH_TIMEOUT_MS 5000

// ========== 内部数据结构 ==========

typedef enum {
    CLI_DISCONNECTED = 0,
    CLI_CONNECTING,
    CLI_AUTHENTICATING,
    CLI_PRODUCING,
    CLI_CONSUMING,
    CLI_RECONNECTING,
} cli_state_t;

typedef struct send_entry_s {
    uint8_t* frame_data;
    size_t frame_len;
    struct send_entry_s* next;
} send_entry_t;

struct mq_client_s {
    mq_client_config_t config;
    int fd;
    tls_session_t* tls;
    bytebuf_t* read_buf;
    volatile cli_state_t state;
    volatile int running;
    char error[256];
    char token[64];
    msg_id_t last_msg_id;

    ez_event_loop_t* el;
    int64_t heartbeat_timer_id;
    int64_t reconnect_timer_id;
    int64_t last_heartbeat_ms;

    // 线程安全发送队列
    pthread_mutex_t send_mutex;
    send_entry_t* send_head;
    send_entry_t* send_tail;
    int send_count;

    // 断线缓冲
    int offline_count;
    int offline_max;
    send_entry_t* offline_head;
    send_entry_t* offline_tail;
    pthread_mutex_t offline_mutex;

    // 重连退避
    int reconnect_attempt;

    // 回调
    mq_on_connect_fn on_connect;
    void* on_connect_ctx;
    mq_on_packet_fn on_packet;
    void* on_packet_ctx;
};

// ========== 前向声明 ==========

static void client_read_handler(ez_event_loop_t* el, int fd, void* data, int mask);
static void client_write_handler(ez_event_loop_t* el, int fd, void* data, int mask);
static int client_heartbeat_timer(ez_event_loop_t* el, int64_t timeId, void* clientData);
static int client_reconnect_timer(ez_event_loop_t* el, int64_t timeId, void* clientData);
static void client_set_error(mq_client_t* cli, const char* fmt, ...);
static int client_do_connect(mq_client_t* cli);
static int client_send_auth(mq_client_t* cli);
static int client_blocking_recv_auth(mq_client_t* cli);
static void client_close_fd(mq_client_t* cli);
static void client_flush_offline(mq_client_t* cli);
static void client_enqueue_send(mq_client_t* cli, send_entry_t* entry);
static void client_trigger_reconnect(mq_client_t* cli);
static int client_build_data_frame(mq_client_t* cli, const char** symbols, int sym_count, int data_type,
                                   const uint8_t* payload, size_t payload_len, uint8_t** out_frame, size_t* out_len);
static int client_build_sub_frame(mq_client_t* cli, const msg_id_t* last_msg_id, const char** symbols, int sym_count,
                                  uint8_t** out_frame, size_t* out_len);
static int client_build_unsub_frame(mq_client_t* cli, const char** symbols, int sym_count,
                                    uint8_t** out_frame, size_t* out_len);

// ========== 辅助函数 ==========

static int64_t now_ms(void) { return ustime() / 1000; }

static void client_set_error(mq_client_t* cli, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cli->error, sizeof(cli->error), fmt, ap);
    va_end(ap);
}

static void free_send_entry(send_entry_t* e) {
    if (!e) return;
    if (e->frame_data) ez_free(e->frame_data);
    ez_free(e);
}

static void free_send_list(send_entry_t* head) {
    while (head) {
        send_entry_t* next = head->next;
        free_send_entry(head);
        head = next;
    }
}

// ========== 生命周期 ==========

mq_client_t* mq_client_create(mq_client_config_t* config) {
    if (!config) return NULL;

    mq_client_t* cli = ez_calloc(1, sizeof(mq_client_t));
    if (!cli) return NULL;

    memcpy(&cli->config, config, sizeof(mq_client_config_t));

    // Apply defaults
    if (cli->config.heartbeat_timeout_ms <= 0) cli->config.heartbeat_timeout_ms = CLI_DEFAULT_HEARTBEAT_MS;
    if (cli->config.reconnect_base_ms <= 0) cli->config.reconnect_base_ms = CLI_DEFAULT_RECONNECT_BASE;
    if (cli->config.reconnect_max_ms <= 0) cli->config.reconnect_max_ms = CLI_DEFAULT_RECONNECT_MAX;
    if (cli->config.send_buf_size <= 0) cli->config.send_buf_size = CLI_DEFAULT_BUF_SIZE;
    if (cli->config.recv_buf_size <= 0) cli->config.recv_buf_size = CLI_DEFAULT_BUF_SIZE;
    if (cli->config.offline_buf_max <= 0) cli->config.offline_buf_max = CLI_DEFAULT_OFFLINE_MAX;

    cli->fd = -1;
    cli->state = CLI_DISCONNECTED;
    cli->running = 0;
    cli->offline_max = cli->config.offline_buf_max;

    cli->read_buf = new_bytebuf(cli->config.recv_buf_size);
    if (!cli->read_buf) {
        ez_free(cli);
        return NULL;
    }

    pthread_mutex_init(&cli->send_mutex, NULL);
    pthread_mutex_init(&cli->offline_mutex, NULL);

    return cli;
}

static void client_close_fd(mq_client_t* cli) {
    if (cli->tls) {
        tls_close(cli->tls);
        cli->tls = NULL;
    } else if (cli->fd >= 0) {
        close(cli->fd);
    }
    cli->fd = -1;
}

void mq_client_disconnect(mq_client_t* cli) {
    if (!cli) return;

    if (cli->el && cli->fd >= 0) {
        ez_delete_file_event(cli->el, cli->fd, AE_READABLE);
        ez_delete_file_event(cli->el, cli->fd, AE_WRITABLE);
    }

    client_close_fd(cli);
    cli->state = CLI_DISCONNECTED;

    // Clear read buffer
    if (cli->read_buf) {
        bytebuf_reset(cli->read_buf);
    }
}

void mq_client_destroy(mq_client_t* cli) {
    if (!cli) return;

    mq_client_disconnect(cli);

    // Free send queue
    pthread_mutex_lock(&cli->send_mutex);
    free_send_list(cli->send_head);
    cli->send_head = cli->send_tail = NULL;
    cli->send_count = 0;
    pthread_mutex_unlock(&cli->send_mutex);

    // Free offline buffer
    pthread_mutex_lock(&cli->offline_mutex);
    free_send_list(cli->offline_head);
    cli->offline_head = cli->offline_tail = NULL;
    cli->offline_count = 0;
    pthread_mutex_unlock(&cli->offline_mutex);

    pthread_mutex_destroy(&cli->send_mutex);
    pthread_mutex_destroy(&cli->offline_mutex);

    if (cli->read_buf) free_bytebuf(cli->read_buf);
    if (cli->el) ez_delete_event_loop(cli->el);

    ez_free(cli);
}

// ========== 连接 + 认证 ==========

static int client_do_connect(mq_client_t* cli) {
    int fd = ez_net_tcp_connect(cli->config.server_addr, cli->config.server_port);
    if (fd < 0) {
        client_set_error(cli, "TCP connect to %s:%d failed", cli->config.server_addr, cli->config.server_port);
        return -1;
    }

    ez_net_set_non_block(fd);
    ez_net_tcp_enable_nodelay(fd);

    if (cli->config.send_buf_size > 0) {
        ez_net_set_send_buf_size(fd, cli->config.send_buf_size);
    }
    if (cli->config.recv_buf_size > 0) {
        ez_net_set_recv_buf_size(fd, cli->config.recv_buf_size);
    }

    cli->fd = fd;

    // TLS handshake if ca_file is set and non-empty
    if (cli->config.ca_file && cli->config.ca_file[0] != '\0') {
        cli->tls = tls_client_connect(cli->config.ca_file, cli->config.cert_file, cli->config.key_file, fd);
        if (!cli->tls) {
            client_set_error(cli, "TLS handshake failed");
            close(fd);
            cli->fd = -1;
            return -1;
        }
    }

    return 0;
}

static int client_send_auth(mq_client_t* cli) {
    // Build AuthRequest protobuf
    Mq__AuthRequest req = MQ__AUTH_REQUEST__INIT;
    req.username = cli->config.username ? cli->config.username : "";
    req.password = cli->config.password ? cli->config.password : "";
    req.role = cli->config.role ? cli->config.role : "producer";

    size_t body_len = mq__auth_request__get_packed_size(&req);
    uint8_t* body = ez_malloc(body_len);
    mq__auth_request__pack(&req, body);

    // Pipeline encode
    uint8_t frame[65536 + FRAME_HEADER_SIZE + 256];
    size_t frame_len = sizeof(frame);
    int ret = pipeline_encode(PKT_AUTH_REQ, body, body_len, frame, &frame_len);
    ez_free(body);

    if (ret != 0) {
        client_set_error(cli, "Pipeline encode failed for AUTH_REQ");
        return -1;
    }

    // Send frame (blocking)
    ssize_t nw;
    if (cli->tls) {
        if (tls_write(cli->tls, frame, frame_len, &nw) != 0) {
            client_set_error(cli, "TLS write AUTH_REQ failed");
            return -1;
        }
    } else {
        if (ez_net_write(cli->fd, (char*)frame, frame_len, &nw) != 0) {
            client_set_error(cli, "Write AUTH_REQ failed");
            return -1;
        }
    }

    return 0;
}

static int client_blocking_recv_auth(mq_client_t* cli) {
    // Use select to wait for AUTH_RESP with timeout
    int64_t deadline = now_ms() + CLI_AUTH_TIMEOUT_MS;
    uint8_t tmp_buf[8192];

    while (now_ms() < deadline) {
        struct timeval tv;
        int64_t remain = deadline - now_ms();
        tv.tv_sec = remain / 1000;
        tv.tv_usec = (remain % 1000) * 1000;

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(cli->fd, &rfds);

        int sel = select(cli->fd + 1, &rfds, NULL, NULL, &tv);
        if (sel <= 0) continue;

        ssize_t nr = 0;
        if (cli->tls) {
            if (tls_read(cli->tls, tmp_buf, sizeof(tmp_buf), &nr) != 0) {
                client_set_error(cli, "TLS read during auth failed");
                return -1;
            }
        } else {
            int ret = ez_net_read(cli->fd, (char*)tmp_buf, sizeof(tmp_buf), &nr);
            if (ret != ANET_OK || nr <= 0) {
                client_set_error(cli, "Read during auth failed");
                return -1;
            }
        }

        if (nr > 0) {
            // Append to read_buf
            if (bytebuf_writeable_size(cli->read_buf) < (size_t)nr) {
                bytebuf_resize(cli->read_buf, cli->read_buf->cap + nr);
            }
            memcpy(bytebuf_writer_pos(cli->read_buf), tmp_buf, nr);
            cli->read_buf->w += nr;
        }

        // Try to decode frame
        uint8_t* frame_data = NULL;
        uint32_t frame_len = 0;
        uint32_t consumed = 0;

        int rc = frame_decode(bytebuf_reader_pos(cli->read_buf), bytebuf_readable_size(cli->read_buf), &consumed,
                              &frame_data, &frame_len);
        if (rc == 1 && frame_data) {
            int pkt_type = -1;
            uint8_t body[65536];
            size_t body_len = sizeof(body);

            if (pipeline_decode(frame_data, frame_len, &pkt_type, body, &body_len) == 0) {
                if (pkt_type == PKT_AUTH_RESP) {
                    Mq__AuthResponse* resp = mq__auth_response__unpack(NULL, body_len, body);
                    if (!resp) {
                        client_set_error(cli, "Failed to unpack AUTH_RESP");
                        return -1;
                    }

                    if (resp->success) {
                        if (resp->token) {
                            strncpy(cli->token, resp->token, sizeof(cli->token) - 1);
                        }
                        mq__auth_response__free_unpacked(resp, NULL);
                        if (cli->config.role && strcmp(cli->config.role, "consumer") == 0) {
                            cli->state = CLI_CONSUMING;
                        } else {
                            cli->state = CLI_PRODUCING;
                        }
                        cli->last_heartbeat_ms = now_ms();

                        // Compact read buffer
                        if (consumed > 0) {
                            cli->read_buf->r += consumed;
                            if (cli->read_buf->r == cli->read_buf->w) {
                                bytebuf_reset(cli->read_buf);
                            }
                        }
                        return 0;
                    } else {
                        client_set_error(cli, "Auth failed: %s", resp->error ? resp->error : "unknown");
                        mq__auth_response__free_unpacked(resp, NULL);
                        return -1;
                    }
                }
            }
        }

        if (rc == -1) {
            client_set_error(cli, "Invalid frame during auth");
            return -1;
        }

        // Compact buffer
        if (consumed > 0) {
            cli->read_buf->r += consumed;
            if (cli->read_buf->r == cli->read_buf->w) {
                bytebuf_reset(cli->read_buf);
            }
        }
    }

    client_set_error(cli, "Auth timeout (%d ms)", CLI_AUTH_TIMEOUT_MS);
    return -1;
}

int mq_client_connect(mq_client_t* cli) {
    if (!cli) return -1;
    if (cli->state == CLI_PRODUCING) return 0;

    cli->state = CLI_CONNECTING;

    if (client_do_connect(cli) != 0) {
        cli->state = CLI_DISCONNECTED;
        return -1;
    }

    cli->state = CLI_AUTHENTICATING;

    // Set fd to blocking for auth phase
    int flags = fcntl(cli->fd, F_GETFL, 0);
    fcntl(cli->fd, F_SETFL, flags & ~O_NONBLOCK);

    if (client_send_auth(cli) != 0) {
        client_close_fd(cli);
        cli->state = CLI_DISCONNECTED;
        return -1;
    }

    if (client_blocking_recv_auth(cli) != 0) {
        client_close_fd(cli);
        cli->state = CLI_DISCONNECTED;
        return -1;
    }

    return 0;
}

// ========== 数据上报 ==========

static int client_build_data_frame(mq_client_t* cli, const char** symbols, int sym_count, int data_type,
                                   const uint8_t* payload, size_t payload_len, uint8_t** out_frame, size_t* out_len) {
    // Build DataMessage protobuf
    Mq__DataMessage dm = MQ__DATA_MESSAGE__INIT;
    dm.n_symbols = sym_count;
    dm.symbols = (char**)symbols;
    dm.data_type = (Mq__DataType)data_type;
    dm.payload.len = payload_len;
    dm.payload.data = (uint8_t*)payload;

    size_t body_len = mq__data_message__get_packed_size(&dm);
    uint8_t* body = ez_malloc(body_len);
    mq__data_message__pack(&dm, body);

    // Pipeline encode
    size_t frame_buf_len = body_len + FRAME_HEADER_SIZE + 2048;
    uint8_t* frame_buf = ez_malloc(frame_buf_len);
    size_t frame_len = frame_buf_len;

    int ret = pipeline_encode(PKT_DATA_WRITE, body, body_len, frame_buf, &frame_len);
    ez_free(body);

    if (ret != 0) {
        ez_free(frame_buf);
        client_set_error(cli, "Pipeline encode failed for DATA_WRITE");
        return -1;
    }

    *out_frame = frame_buf;
    *out_len = frame_len;
    return 0;
}

static void client_enqueue_send(mq_client_t* cli, send_entry_t* entry) {
    pthread_mutex_lock(&cli->send_mutex);
    entry->next = NULL;
    if (cli->send_tail) {
        cli->send_tail->next = entry;
    } else {
        cli->send_head = entry;
    }
    cli->send_tail = entry;
    cli->send_count++;
    pthread_mutex_unlock(&cli->send_mutex);

    // Register writable if event loop is running
    if (cli->el && cli->fd >= 0) {
        ez_create_file_event(cli->el, cli->fd, AE_WRITABLE, client_write_handler, cli);
    }
}

int mq_client_publish_raw(mq_client_t* cli, const char** symbols, int sym_count, int data_type, const uint8_t* payload,
                          size_t payload_len) {
    if (!cli) return -1;

    uint8_t* frame_data = NULL;
    size_t frame_len = 0;

    if (client_build_data_frame(cli, symbols, sym_count, data_type, payload, payload_len, &frame_data, &frame_len) !=
        0) {
        return -1;
    }

    send_entry_t* entry = ez_calloc(1, sizeof(send_entry_t));
    entry->frame_data = frame_data;
    entry->frame_len = frame_len;

    // Check state: if not producing, buffer offline
    if (cli->state != CLI_PRODUCING) {
        pthread_mutex_lock(&cli->offline_mutex);
        if (cli->offline_count >= cli->offline_max) {
            pthread_mutex_unlock(&cli->offline_mutex);
            free_send_entry(entry);
            client_set_error(cli, "Offline buffer full (%d)", cli->offline_max);
            return -1;
        }
        entry->next = NULL;
        if (cli->offline_tail) {
            cli->offline_tail->next = entry;
        } else {
            cli->offline_head = entry;
        }
        cli->offline_tail = entry;
        cli->offline_count++;
        pthread_mutex_unlock(&cli->offline_mutex);
        return 0;
    }

    client_enqueue_send(cli, entry);
    return 0;
}

int mq_client_publish_trade(mq_client_t* cli, const char** symbols, int sym_count, double price, int64_t volume,
                            int direction, int64_t trade_time) {
    Mq__TradeData td = MQ__TRADE_DATA__INIT;
    td.price = price;
    td.volume = volume;
    td.direction = direction;
    td.trade_time = trade_time;

    size_t payload_len = mq__trade_data__get_packed_size(&td);
    uint8_t* payload = ez_malloc(payload_len);
    mq__trade_data__pack(&td, payload);

    int ret = mq_client_publish_raw(cli, symbols, sym_count, MQ__DATA_TYPE__TRADE, payload, payload_len);
    ez_free(payload);
    return ret;
}

int mq_client_publish_order(mq_client_t* cli, const char** symbols, int sym_count, double price, int64_t volume,
                            int order_type, int direction, int64_t order_time, int is_cancel) {
    Mq__OrderData od = MQ__ORDER_DATA__INIT;
    od.price = price;
    od.volume = volume;
    od.order_type = order_type;
    od.direction = direction;
    od.order_time = order_time;
    od.is_cancel = is_cancel;

    size_t payload_len = mq__order_data__get_packed_size(&od);
    uint8_t* payload = ez_malloc(payload_len);
    mq__order_data__pack(&od, payload);

    int ret = mq_client_publish_raw(cli, symbols, sym_count, MQ__DATA_TYPE__ORDER, payload, payload_len);
    ez_free(payload);
    return ret;
}

// ========== 订阅管理 ==========

static int client_build_sub_frame(mq_client_t* cli, const msg_id_t* last_msg_id, const char** symbols, int sym_count,
                                  uint8_t** out_frame, size_t* out_len) {
    Mq__SubscribeRequest req = MQ__SUBSCRIBE_REQUEST__INIT;
    Mq__MsgId msg_id = MQ__MSG_ID__INIT;
    if (last_msg_id) {
        msg_id.timestamp = last_msg_id->timestamp;
        msg_id.sequence = last_msg_id->sequence;
        req.last_msg_id = &msg_id;
    }
    req.n_symbols = sym_count;
    req.symbols = (char**)symbols;

    size_t body_len = mq__subscribe_request__get_packed_size(&req);
    uint8_t* body = ez_malloc(body_len);
    mq__subscribe_request__pack(&req, body);

    size_t frame_buf_len = body_len + FRAME_HEADER_SIZE + 2048;
    uint8_t* frame_buf = ez_malloc(frame_buf_len);
    size_t frame_len = frame_buf_len;

    int ret = pipeline_encode(PKT_SUB_REQ, body, body_len, frame_buf, &frame_len);
    ez_free(body);

    if (ret != 0) {
        ez_free(frame_buf);
        return -1;
    }

    *out_frame = frame_buf;
    *out_len = frame_len;
    return 0;
}

static int client_build_unsub_frame(mq_client_t* cli, const char** symbols, int sym_count,
                                    uint8_t** out_frame, size_t* out_len) {
    Mq__UnsubscribeRequest req = MQ__UNSUBSCRIBE_REQUEST__INIT;
    req.n_symbols = sym_count;
    req.symbols = (char**)symbols;

    size_t body_len = mq__unsubscribe_request__get_packed_size(&req);
    uint8_t* body = ez_malloc(body_len);
    mq__unsubscribe_request__pack(&req, body);

    size_t frame_buf_len = body_len + FRAME_HEADER_SIZE + 2048;
    uint8_t* frame_buf = ez_malloc(frame_buf_len);
    size_t frame_len = frame_buf_len;

    int ret = pipeline_encode(PKT_UNSUB_REQ, body, body_len, frame_buf, &frame_len);
    ez_free(body);

    if (ret != 0) {
        ez_free(frame_buf);
        return -1;
    }

    *out_frame = frame_buf;
    *out_len = frame_len;
    return 0;
}

int mq_client_subscribe(mq_client_t* cli, const msg_id_t* last_msg_id, const char** symbols, int sym_count) {
    if (!cli || !symbols || sym_count <= 0) return -1;

    uint8_t* frame_data = NULL;
    size_t frame_len = 0;

    if (client_build_sub_frame(cli, last_msg_id, symbols, sym_count, &frame_data, &frame_len) != 0) {
        return -1;
    }

    send_entry_t* entry = ez_calloc(1, sizeof(send_entry_t));
    entry->frame_data = frame_data;
    entry->frame_len = frame_len;

    if (cli->state != CLI_CONSUMING) {
        pthread_mutex_lock(&cli->offline_mutex);
        if (cli->offline_count >= cli->offline_max) {
            pthread_mutex_unlock(&cli->offline_mutex);
            free_send_entry(entry);
            return -1;
        }
        entry->next = NULL;
        if (cli->offline_tail) {
            cli->offline_tail->next = entry;
        } else {
            cli->offline_head = entry;
        }
        cli->offline_tail = entry;
        cli->offline_count++;
        pthread_mutex_unlock(&cli->offline_mutex);
        return 0;
    }

    client_enqueue_send(cli, entry);
    return 0;
}

int mq_client_unsubscribe(mq_client_t* cli, const char** symbols, int sym_count) {
    if (!cli || !symbols || sym_count <= 0) return -1;

    uint8_t* frame_data = NULL;
    size_t frame_len = 0;

    if (client_build_unsub_frame(cli, symbols, sym_count, &frame_data, &frame_len) != 0) {
        return -1;
    }

    send_entry_t* entry = ez_calloc(1, sizeof(send_entry_t));
    entry->frame_data = frame_data;
    entry->frame_len = frame_len;
    client_enqueue_send(cli, entry);
    return 0;
}

msg_id_t mq_client_get_last_msg_id(mq_client_t* cli) {
    msg_id_t id = {0, 0};
    if (!cli) return id;
    return cli->last_msg_id;
}

// ========== 事件循环 ==========

void mq_client_set_on_connect(mq_client_t* cli, mq_on_connect_fn fn, void* ctx) {
    if (cli) {
        cli->on_connect = fn;
        cli->on_connect_ctx = ctx;
    }
}

void mq_client_set_on_packet(mq_client_t* cli, mq_on_packet_fn fn, void* ctx) {
    if (cli) {
        cli->on_packet = fn;
        cli->on_packet_ctx = ctx;
    }
}

static void client_read_handler(ez_event_loop_t* el, int fd, void* data, int mask) {
    (void)el;
    (void)fd;
    (void)mask;
    mq_client_t* cli = (mq_client_t*)data;

    uint8_t tmp[8192];
    ssize_t nr = 0;

    if (cli->tls) {
        if (tls_read(cli->tls, tmp, sizeof(tmp), &nr) != 0) {
            client_trigger_reconnect(cli);
            return;
        }
    } else {
        int ret = ez_net_read(cli->fd, (char*)tmp, sizeof(tmp), &nr);
        if (ret != ANET_OK || nr <= 0) {
            if (ret != ANET_EAGAIN) {
                client_trigger_reconnect(cli);
            }
            return;
        }
    }

    if (nr == 0) return;

    // Append to read buffer
    if (bytebuf_writeable_size(cli->read_buf) < (size_t)nr) {
        bytebuf_resize(cli->read_buf, cli->read_buf->cap + nr + 4096);
    }
    memcpy(bytebuf_writer_pos(cli->read_buf), tmp, nr);
    cli->read_buf->w += nr;

    // Decode frames
    while (1) {
        uint8_t* frame_data = NULL;
        uint32_t frame_len = 0;
        uint32_t consumed = 0;

        int rc = frame_decode(bytebuf_reader_pos(cli->read_buf), bytebuf_readable_size(cli->read_buf), &consumed,
                              &frame_data, &frame_len);
        if (rc != 1) {
            if (rc == -1) {
                client_trigger_reconnect(cli);
                return;
            }
            break;  // need more data
        }

        int pkt_type = -1;
        uint8_t body[65536];
        size_t body_len = sizeof(body);

        if (pipeline_decode(frame_data, frame_len, &pkt_type, body, &body_len) == 0) {
            switch (pkt_type) {
                case PKT_HEARTBEAT:
                    cli->last_heartbeat_ms = now_ms();
                    // Reply heartbeat
                    {
                        Mq__Heartbeat hb = MQ__HEARTBEAT__INIT;
                        hb.timestamp = ustime();
                        size_t hb_len = mq__heartbeat__get_packed_size(&hb);
                        uint8_t* hb_body = ez_malloc(hb_len);
                        mq__heartbeat__pack(&hb, hb_body);

                        uint8_t hb_frame[8192];
                        size_t hb_frame_len = sizeof(hb_frame);
                        if (pipeline_encode(PKT_HEARTBEAT, hb_body, hb_len, hb_frame, &hb_frame_len) == 0) {
                            send_entry_t* entry = ez_calloc(1, sizeof(send_entry_t));
                            entry->frame_data = ez_malloc(hb_frame_len);
                            memcpy(entry->frame_data, hb_frame, hb_frame_len);
                            entry->frame_len = hb_frame_len;
                            client_enqueue_send(cli, entry);
                        }
                        ez_free(hb_body);
                    }
                    break;
                case PKT_DATA_PUSH:
                    {
                        Mq__DataMessage* dm = mq__data_message__unpack(NULL, body_len, body);
                        if (dm) {
                            if (dm->id) {
                                cli->last_msg_id.timestamp = dm->id->timestamp;
                                cli->last_msg_id.sequence = dm->id->sequence;
                            }
                            if (cli->on_packet) {
                                cli->on_packet(cli->on_packet_ctx, pkt_type, body, body_len);
                            }
                            mq__data_message__free_unpacked(dm, NULL);
                        }
                    }
                    break;
                default:
                    if (cli->on_packet) {
                        cli->on_packet(cli->on_packet_ctx, pkt_type, body, body_len);
                    }
                    break;
            }
        }

        // Advance reader
        cli->read_buf->r += consumed;
    }

    // Compact buffer if all data consumed
    if (cli->read_buf->r > 0 && cli->read_buf->r == cli->read_buf->w) {
        bytebuf_reset(cli->read_buf);
    } else if (cli->read_buf->r > cli->read_buf->cap / 2) {
        memmove(cli->read_buf->data, cli->read_buf->data + cli->read_buf->r, cli->read_buf->w - cli->read_buf->r);
        cli->read_buf->w -= cli->read_buf->r;
        cli->read_buf->r = 0;
    }

    // Check send queue: register writable if non-empty
    pthread_mutex_lock(&cli->send_mutex);
    int has_pending = (cli->send_head != NULL);
    pthread_mutex_unlock(&cli->send_mutex);
    if (has_pending) {
        ez_create_file_event(cli->el, cli->fd, AE_WRITABLE, client_write_handler, cli);
    }
}

static void client_write_handler(ez_event_loop_t* el, int fd, void* data, int mask) {
    (void)el;
    (void)fd;
    (void)mask;
    mq_client_t* cli = (mq_client_t*)data;

    while (1) {
        pthread_mutex_lock(&cli->send_mutex);
        send_entry_t* entry = cli->send_head;
        if (!entry) {
            pthread_mutex_unlock(&cli->send_mutex);
            // Queue empty, unregister writable
            ez_delete_file_event(cli->el, cli->fd, AE_WRITABLE);
            return;
        }
        cli->send_head = entry->next;
        if (!cli->send_head) cli->send_tail = NULL;
        cli->send_count--;
        pthread_mutex_unlock(&cli->send_mutex);

        // Write frame
        ssize_t nw = 0;
        if (cli->tls) {
            if (tls_write(cli->tls, entry->frame_data, entry->frame_len, &nw) != 0) {
                free_send_entry(entry);
                client_trigger_reconnect(cli);
                return;
            }
        } else {
            if (ez_net_write(cli->fd, (char*)entry->frame_data, entry->frame_len, &nw) != 0) {
                free_send_entry(entry);
                client_trigger_reconnect(cli);
                return;
            }
        }

        free_send_entry(entry);
    }
}

static int client_heartbeat_timer(ez_event_loop_t* el, int64_t timeId, void* clientData) {
    (void)el;
    (void)timeId;
    mq_client_t* cli = (mq_client_t*)clientData;

    if (cli->state == CLI_PRODUCING || cli->state == CLI_CONSUMING) {
        int64_t elapsed = now_ms() - cli->last_heartbeat_ms;
        if (elapsed > cli->config.heartbeat_timeout_ms) {
            log_warn("Heartbeat timeout: %ld ms since last heartbeat", (long)elapsed);
            client_trigger_reconnect(cli);
        }
    }

    return AE_TIMER_NEXT;
}

// ========== 断线重连 ==========

static void client_flush_offline(mq_client_t* cli) {
    pthread_mutex_lock(&cli->offline_mutex);
    send_entry_t* head = cli->offline_head;
    cli->offline_head = NULL;
    cli->offline_tail = NULL;
    int count = cli->offline_count;
    cli->offline_count = 0;
    pthread_mutex_unlock(&cli->offline_mutex);

    if (!head) return;

    // Move all offline entries to send queue
    send_entry_t* e = head;
    while (e) {
        send_entry_t* next = e->next;
        e->next = NULL;
        client_enqueue_send(cli, e);
        e = next;
    }

    log_info("Flushed %d offline messages to send queue", count);
}

static void client_trigger_reconnect(mq_client_t* cli) {
    if (cli->state == CLI_RECONNECTING || cli->state == CLI_DISCONNECTED) return;

    cli->state = CLI_RECONNECTING;
    cli->reconnect_attempt = 0;

    if (cli->on_connect) {
        cli->on_connect(cli->on_connect_ctx, 0);
    }

    // Clean up current connection
    if (cli->el && cli->fd >= 0) {
        ez_delete_file_event(cli->el, cli->fd, AE_READABLE);
        ez_delete_file_event(cli->el, cli->fd, AE_WRITABLE);
    }
    client_close_fd(cli);

    if (cli->read_buf) bytebuf_reset(cli->read_buf);

    // Move send queue to offline buffer
    pthread_mutex_lock(&cli->send_mutex);
    send_entry_t* send_head = cli->send_head;
    cli->send_head = cli->send_tail = NULL;
    cli->send_count = 0;
    pthread_mutex_unlock(&cli->send_mutex);

    if (send_head) {
        pthread_mutex_lock(&cli->offline_mutex);
        // Append send queue to offline buffer
        send_entry_t* tail = send_head;
        while (tail->next) tail = tail->next;

        if (cli->offline_tail) {
            cli->offline_tail->next = send_head;
        } else {
            cli->offline_head = send_head;
        }
        cli->offline_tail = tail;
        // Count entries (approximate, don't worry about exact count here)
        send_entry_t* p = send_head;
        while (p) {
            cli->offline_count++;
            p = p->next;
        }
        pthread_mutex_unlock(&cli->offline_mutex);
    }

    // Start reconnect timer with base delay
    if (cli->el) {
        cli->reconnect_timer_id =
            ez_create_time_event(cli->el, cli->config.reconnect_base_ms, client_reconnect_timer, cli);
    }
}

static int client_reconnect_timer(ez_event_loop_t* el, int64_t timeId, void* clientData) {
    (void)el;
    (void)timeId;
    mq_client_t* cli = (mq_client_t*)clientData;

    if (cli->state != CLI_RECONNECTING) return AE_TIMER_END;

    log_info("Reconnect attempt %d...", cli->reconnect_attempt + 1);

    // Try to connect
    if (client_do_connect(cli) == 0) {
        // Set fd to blocking for auth phase
        int flags = fcntl(cli->fd, F_GETFL, 0);
        fcntl(cli->fd, F_SETFL, flags & ~O_NONBLOCK);

        // Send auth
        if (client_send_auth(cli) == 0 && client_blocking_recv_auth(cli) == 0) {
            // Auth success — re-register fd in event loop
            ez_net_set_non_block(cli->fd);
            ez_create_file_event(cli->el, cli->fd, AE_READABLE, client_read_handler, cli);

            if (cli->config.role && strcmp(cli->config.role, "consumer") == 0) {
                cli->state = CLI_CONSUMING;
            } else {
                cli->state = CLI_PRODUCING;
            }
            cli->last_heartbeat_ms = now_ms();
            cli->reconnect_attempt = 0;

            if (cli->on_connect) {
                cli->on_connect(cli->on_connect_ctx, 1);
            }

            // Flush offline buffer
            client_flush_offline(cli);

            log_info("Reconnected successfully");
            return AE_TIMER_END;
        }

        // Auth failed, close and retry
        client_close_fd(cli);
    }

    // Exponential backoff: base * 2^attempt, capped at max
    cli->reconnect_attempt++;
    int delay = cli->config.reconnect_base_ms * (1 << (cli->reconnect_attempt - 1));
    if (delay > cli->config.reconnect_max_ms) {
        delay = cli->config.reconnect_max_ms;
    }

    log_info("Reconnect failed, next attempt in %d ms", delay);
    cli->reconnect_timer_id = ez_create_time_event(cli->el, delay, client_reconnect_timer, cli);

    return AE_TIMER_END;  // Remove this timer instance; new one was created above
}

void mq_client_run(mq_client_t* cli) {
    if (!cli || (cli->state != CLI_PRODUCING && cli->state != CLI_CONSUMING)) return;

    cli->el = ez_create_event_loop(1024);
    if (!cli->el) return;

    cli->running = 1;

    // Set fd non-blocking for event loop
    ez_net_set_non_block(cli->fd);

    // Register read handler
    ez_create_file_event(cli->el, cli->fd, AE_READABLE, client_read_handler, cli);

    // Register heartbeat timer
    cli->heartbeat_timer_id =
        ez_create_time_event(cli->el, cli->config.heartbeat_timeout_ms / 3, client_heartbeat_timer, cli);

    // Flush any pending offline messages
    client_flush_offline(cli);

    // Run event loop
    ez_run_event_loop(cli->el);

    cli->running = 0;
}

void mq_client_stop(mq_client_t* cli) {
    if (!cli || !cli->el) return;
    cli->running = 0;
    ez_stop_event_loop(cli->el);
}

// ========== 状态查询 ==========

int mq_client_is_connected(mq_client_t* cli) { return cli && (cli->state == CLI_PRODUCING || cli->state == CLI_CONSUMING); }

const char* mq_client_get_error(mq_client_t* cli) { return cli ? cli->error : "null client"; }
