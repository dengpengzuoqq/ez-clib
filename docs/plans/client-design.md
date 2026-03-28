# MQ Producer Client 详细设计

## 1. 目录结构

```
src/client/
├── CMakeLists.txt
├── client.h             # 对外 API
├── client.c             # 核心：连接、认证、写入、事件循环、重连
├── tls_client.h         # 客户端 TLS API
└── tls_client.c         # OpenSSL TLS connect 实现
test/
└── client_test.c
```

## 2. API 设计 (client.h)

```c
// ---------- 配置 ----------
typedef struct mq_client_config_s {
    char* server_addr;
    int   server_port;
    char* username;
    char* password;
    char* ca_file;            // TLS CA 证书（NULL=不验证服务端，空字符串=不启用TLS）
    char* cert_file;          // TLS 客户端证书（可选）
    char* key_file;           // TLS 客户端私钥（可选）
    int   heartbeat_timeout_ms;   // 心跳超时，默认 90000 (90s)
    int   reconnect_base_ms;     // 重连初始间隔，默认 1000 (1s)
    int   reconnect_max_ms;      // 重连最大间隔，默认 30000 (30s)
    int   send_buf_size;         // 发送缓冲区大小，默认 65536
    int   recv_buf_size;         // 接收缓冲区大小，默认 65536
    int   offline_buf_max;       // 断线缓冲最大条数，默认 100000
} mq_client_config_t;

// ---------- 回调 ----------
typedef void (*mq_on_connect_fn)(void* ctx, int connected);
typedef void (*mq_on_packet_fn)(void* ctx, int pkt_type,
                                const uint8_t* body, size_t body_len);

// ---------- 句柄 ----------
typedef struct mq_client_s mq_client_t;

// ---------- 生命周期 ----------
mq_client_t* mq_client_create(mq_client_config_t* config);
int  mq_client_connect(mq_client_t* cli);      // 阻塞连接+认证，返回 0 成功
void mq_client_disconnect(mq_client_t* cli);     // 关闭连接（不销毁）
void mq_client_destroy(mq_client_t* cli);

// ---------- 数据上报（线程安全） ----------
int mq_client_publish_trade(mq_client_t* cli,
    const char** symbols, int sym_count,
    double price, int64_t volume, int direction, int64_t trade_time);

int mq_client_publish_order(mq_client_t* cli,
    const char** symbols, int sym_count,
    double price, int64_t volume,
    int order_type, int direction, int64_t order_time, int is_cancel);

int mq_client_publish_raw(mq_client_t* cli,
    const char** symbols, int sym_count,
    int data_type, const uint8_t* payload, size_t payload_len);

// ---------- 事件循环 ----------
void mq_client_set_on_connect(mq_client_t* cli, mq_on_connect_fn fn, void* ctx);
void mq_client_set_on_packet(mq_client_t* cli, mq_on_packet_fn fn, void* ctx);
void mq_client_run(mq_client_t* cli);    // 阻塞运行
void mq_client_stop(mq_client_t* cli);   // 从任意线程调用，停止事件循环

// ---------- 状态 ----------
int  mq_client_is_connected(mq_client_t* cli);
const char* mq_client_get_error(mq_client_t* cli);
```

## 3. 内部数据结构

```c
// 线程安全发送队列条目
typedef struct send_entry_s {
    uint8_t* frame_data;    // 已 pipeline_encode 的帧数据
    size_t   frame_len;
    struct send_entry_s* next;
} send_entry_t;

// 断线缓冲条目（复用 send_entry_t）

// 客户端状态
typedef enum {
    CLI_DISCONNECTED = 0,
    CLI_CONNECTING,
    CLI_AUTHENTICATING,
    CLI_PRODUCING,
    CLI_RECONNECTING,
} cli_state_t;

struct mq_client_s {
    mq_client_config_t config;
    int              fd;
    tls_session_t*   tls;
    bytebuf_t*       read_buf;       // 接收缓冲区（半帧处理）
    volatile cli_state_t state;
    volatile int     running;         // 事件循环运行标志
    char             error[256];
    char             token[64];       // 认证 token

    ez_event_loop_t* el;
    int64_t          heartbeat_timer_id;
    int64_t          reconnect_timer_id;
    time_t           last_heartbeat;  // 上次收到心跳时间

    // 线程安全发送队列 (I/O 线程消费)
    pthread_mutex_t  send_mutex;
    send_entry_t*    send_head;
    send_entry_t*    send_tail;

    // 断线缓冲
    int              offline_count;
    int              offline_max;
    send_entry_t*    offline_head;
    send_entry_t*    offline_tail;
    pthread_mutex_t  offline_mutex;

    // 回调
    mq_on_connect_fn on_connect;  void* on_connect_ctx;
    mq_on_packet_fn  on_packet;   void* on_packet_ctx;
};
```

## 4. 线程模型

```
业务线程 (N个)              I/O 线程 (1个)
     |                           |
     | publish_trade()           | mq_client_run()
     | publish_order()           |   ez_event_loop
     |        |                  |     read_handler: 帧解码+分发
     |        v                  |     write_handler: 发送队列
     | send_mutex 加锁            |     heartbeat_timer
     | enqueue to send_queue     |     reconnect_timer
     | send_mutex 解锁            |
     |                           |
     +---------------------------+
```

**关键设计**：
- `publish_*` API 通过 `send_mutex` 保护发送队列，业务线程可直接调用
- I/O 线程在事件循环中消费发送队列
- `stop()` 通过 `ez_stop_event_loop` 安全退出

## 5. 核心流程

### 5.1 连接+认证 (mq_client_connect)

```
1. ez_net_tcp_connect(addr, port) -> fd
2. ez_net_set_non_block(fd)
3. ez_net_tcp_enable_nodelay(fd)
4. 如果 ca_file 非空: tls_client_connect(ca_file, cert_file, key_file, fd)
5. 构造 AuthRequest{username, password, role="producer"} -> protobuf 序列化
6. pipeline_encode(PKT_AUTH_REQ, body) -> send
7. 阻塞等待接收 AUTH_RESP（select + pipeline_decode）
8. 检查 resp.success:
   成功: state=PRODUCING, 保存 token
   失败: 关闭 fd, 返回 -1
```

### 5.2 数据写入 (publish_trade / publish_order)

```
1. 构造 TradeData/OrderData protobuf -> 序列化为 payload
2. 构造 DataMessage{symbols, data_type, payload} -> 序列化为 body
3. pipeline_encode(PKT_DATA_WRITE, body) -> frame_data + frame_len
4. 加锁 send_mutex
5. 如果 state != PRODUCING: 放入 offline 缓冲队列
6. 否则: 放入 send 发送队列
7. 解锁
8. 唤醒 I/O 线程（设置 fd 为 AE_WRITABLE）
```

### 5.3 事件循环 (mq_client_run)

```
1. el = ez_create_event_loop(16)
2. 注册 fd: AE_READABLE -> read_handler
3. 注册定时器: heartbeat_timer (heartbeat_timeout_ms)
4. 处理 offline 补发: 如果 offline 队列非空且 state=PRODUCING，flush 到 send 队列
5. ez_run_event_loop(el)
```

### 5.4 read_handler

```
1. tls_read / ez_net_read -> 追加到 read_buf
2. 循环 frame_decode -> pipeline_decode:
   - PKT_HEARTBEAT: 更新 last_heartbeat, 回复心跳
   - 其他: 调用 on_packet 回调
   - 解码错误: 触发 reconnect
   - 读取错误: 触发 reconnect
3. 检查 send 队列: 如果非空，注册 AE_WRITABLE
```

### 5.5 write_handler (AE_WRITABLE)

```
1. 从 send 队列取出条目
2. tls_write / ez_net_write
3. 队列空时取消 AE_WRITABLE 注册
4. 如果是 offline 补发的条目，free 并调整计数
```

### 5.6 heartbeat_timer

```
1. if now - last_heartbeat > heartbeat_timeout_ms: 触发 reconnect
2. 否则: AE_TIMER_NEXT
```

### 5.7 reconnect 流程

```
1. state = RECONNECTING
2. on_connect(ctx, 0)
3. disconnect() // 关闭 fd/tls
4. 启动 reconnect_timer
5. reconnect_timer 回调:
   a. 尝试 connect()
   b. 成功: 删除 reconnect_timer, 发送 AUTH_REQ
      - 认证成功: state=PRODUCING, on_connect(ctx,1), flush offline 队列
      - 认证失败: 关闭, 保持 RECONNECTING, 继续退避重试
   c. 失败: 指数退避 (base * 2^n, 上限 max), AE_TIMER_NEXT
```

## 6. TLS 客户端实现

服务端 tls.h 只有 `tls_accept`，客户端需新增：

```c
// tls_client.h
tls_session_t* tls_client_connect(
    const char* ca_file,     // CA 证书路径
    const char* cert_file,   // 客户端证书（可为 NULL）
    const char* key_file,    // 客户端私钥（可为 NULL）
    int fd                   // 已连接的 TCP fd
);
```

实现要点：
- 创建 `SSL_CTX*` 使用 `TLS_client_method()`
- 加载 CA 证书（如有）用于验证服务端
- 加载客户端证书/私钥（如有）
- `SSL_new` + `SSL_set_fd` + `SSL_connect`
- 封装为 `tls_session_t*`，复用 `tls_read/tls_write/tls_close`

## 7. 构建配置

```cmake
# src/client/CMakeLists.txt
add_library(mq_client STATIC client.c tls_client.c)
target_include_directories(mq_client PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(mq_client mq_server ez_cutil_static mq_proto lzma ssl crypto pthread)
```

## 8. 测试设计

### 单元测试（不启动 Server）

| 测试 | 内容 |
|------|------|
| create_destroy | 创建/销毁 |
| config_defaults | 默认配置值 |
| trade_encode | TradeData -> DataMessage -> pipeline roundtrip |
| order_encode | OrderData -> DataMessage -> pipeline roundtrip |
| disconnected_reject | 未连接时 publish 返回 -1，数据进入 offline 缓冲 |

### 集成测试（启动 Server）

| 测试 | 内容 |
|------|------|
| connect_auth | 连接 + 认证成功 |
| auth_fail | 错误密码认证失败 |
| publish_trade | 上报成交，验证存储 |
| publish_order | 上报委托，验证存储 |
| multi_symbol | 多标的 |
| heartbeat | 心跳收发 |
| reconnect | 杀服务端 -> 重连恢复 |

## 9. 文件修改清单

| 文件 | 操作 |
|------|------|
| src/client/client.h | 新建 |
| src/client/client.c | 新建 |
| src/client/tls_client.h | 新建 |
| src/client/tls_client.c | 新建 |
| src/client/CMakeLists.txt | 新建 |
| src/CMakeLists.txt | 修改 (ADD_SUBDIRECTORY client) |
| test/client_test.c | 新建 |
| test/CMakeLists.txt | 修改 |
