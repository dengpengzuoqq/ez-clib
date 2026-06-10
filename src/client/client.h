#ifndef MQ_CLIENT_H
#define MQ_CLIENT_H

#include <stddef.h>
#include <stdint.h>
#include "proto/msg_id.h"

// ========== 配置 ==========

typedef struct mq_client_config_s {
    char* server_addr;
    int server_port;
    char* username;
    char* password;
    char* ca_file;             // TLS CA 证书（NULL=不验证服务端，空字符串=不启用TLS）
    char* cert_file;           // TLS 客户端证书（可选）
    char* key_file;            // TLS 客户端私钥（可选）
    int heartbeat_timeout_ms;  // 心跳超时，默认 90000 (90s)
    int reconnect_base_ms;     // 重连初始间隔，默认 1000 (1s)
    int reconnect_max_ms;      // 重连最大间隔，默认 30000 (30s)
    int send_buf_size;         // 发送缓冲区大小，默认 65536
    int recv_buf_size;         // 接收缓冲区大小，默认 65536
    int offline_buf_max;       // 断线缓冲最大条数，默认 100000
    char* role;                // "producer" | "consumer"
} mq_client_config_t;

// ========== 回调 ==========

typedef void (*mq_on_connect_fn)(void* ctx, int connected);
typedef void (*mq_on_packet_fn)(void* ctx, int pkt_type, const uint8_t* body, size_t body_len);

// ========== 句柄 ==========

typedef struct mq_client_s mq_client_t;

// ========== 生命周期 ==========

mq_client_t* mq_client_create(mq_client_config_t* config);
int mq_client_connect(mq_client_t* cli);      // 阻塞连接+认证，返回 0 成功
void mq_client_disconnect(mq_client_t* cli);  // 关闭连接（不销毁）
void mq_client_destroy(mq_client_t* cli);

// ========== 数据上报（线程安全） ==========

int mq_client_publish_trade(mq_client_t* cli, const char** symbols, int sym_count, double price, int64_t volume,
                            int direction, int64_t trade_time);

int mq_client_publish_order(mq_client_t* cli, const char** symbols, int sym_count, double price, int64_t volume,
                            int order_type, int direction, int64_t order_time, int is_cancel);

int mq_client_publish_raw(mq_client_t* cli, const char** symbols, int sym_count, int data_type, const uint8_t* payload,
                          size_t payload_len);

// ========== 订阅管理 ==========

int mq_client_subscribe(mq_client_t* cli, const msg_id_t* last_msg_id, const char** symbols, int sym_count);
int mq_client_unsubscribe(mq_client_t* cli, const char** symbols, int sym_count);
msg_id_t mq_client_get_last_msg_id(mq_client_t* cli);

// ========== 事件循环 ==========

void mq_client_set_on_connect(mq_client_t* cli, mq_on_connect_fn fn, void* ctx);
void mq_client_set_on_packet(mq_client_t* cli, mq_on_packet_fn fn, void* ctx);
void mq_client_run(mq_client_t* cli);   // 阻塞运行
void mq_client_stop(mq_client_t* cli);  // 从任意线程调用，停止事件循环

// ========== 状态 ==========

int mq_client_is_connected(mq_client_t* cli);
const char* mq_client_get_error(mq_client_t* cli);

#endif  // MQ_CLIENT_H
