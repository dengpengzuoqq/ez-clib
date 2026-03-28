# MQ Producer Client 实现计划

> 日期: 2026-03-28
> 状态: 待实施

## 已完成

### 服务端修复

1. **Producer 状态机 bug** — `src/server/server.c` handle_auth 中 producer 认证后直接设置 `sess->state = STATE_PRODUCING`
2. **TLS 写路径** — `src/server/session.h` 新增 `tls_session_t* tls` 字段；`src/server/server.c` send_response 根据 `sess->tls` 选择 `tls_write` 或 `ez_net_write`

### 客户端设计文档

- 需求分析: `docs/plans/client-requirements.md`
- 详细设计: `docs/plans/client-design.md`

## 待实施：客户端模块

### 目录结构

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

### 任务拆解

| 序号 | 任务 | 文件 | 说明 |
|------|------|------|------|
| T1 | TLS 客户端连接 | src/client/tls_client.h, tls_client.c | `tls_client_connect(ca, cert, key, fd)`，复用 tls_read/write/close |
| T2 | 客户端核心 | src/client/client.h, client.c | create/destroy, connect+认证, publish_trade/order/raw, send_entry 队列 + send_mutex 线程安全 |
| T3 | 事件循环+心跳 | client.c (续) | mq_client_run/stop, read_handler(帧解码+分发), write_handler(发送队列消费), heartbeat_timer |
| T4 | 断线重连+离线缓冲 | client.c (续) | 断线检测, reconnect_timer 指数退避(1s~30s), offline 缓冲队列(上限10万条), 重连后 flush |
| T5 | 构建集成 | CMakeLists.txt x3 | src/client/CMakeLists.txt, 修改 src/CMakeLists.txt, 修改 test/CMakeLists.txt |
| T6 | 测试 | test/client_test.c | 单元测试(4个) + 集成测试(7个) |
| T7 | 回归测试 | - | 全量测试(31+7) |

### 依赖关系

```
T1 -> T2 -> T3 -> T4 -> T5 -> T6 -> T7
```

### 关键 API 设计

```c
// 生命周期
mq_client_t* mq_client_create(mq_client_config_t* config);
int  mq_client_connect(mq_client_t* cli);      // 阻塞连接+认证
void mq_client_disconnect(mq_client_t* cli);
void mq_client_destroy(mq_client_t* cli);

// 数据上报（线程安全，多线程可并发调用）
int mq_client_publish_trade(mq_client_t* cli,
    const char** symbols, int sym_count,
    double price, int64_t volume, int direction, int64_t trade_time);
int mq_client_publish_order(mq_client_t* cli,
    const char** symbols, int sym_count,
    double price, int64_t volume,
    int order_type, int direction, int64_t order_time, int is_cancel);

// 事件循环
void mq_client_run(mq_client_t* cli);    // 阻塞运行（I/O线程）
void mq_client_stop(mq_client_t* cli);   // 从任意线程调用

// 状态
int  mq_client_is_connected(mq_client_t* cli);
const char* mq_client_get_error(mq_client_t* cli);
```

### 线程模型

```
业务线程(N个)                    I/O线程(1个)
    |  publish_trade/order               |  mq_client_run()
    |  send_mutex 加锁                   |    read_handler: 帧解码+分发
    |  入队 send_queue / offline_queue     |    write_handler: 发送队列消费
    |  send_mutex 解锁                   |    heartbeat_timer: 超时检测
    |                                     |    reconnect_timer: 退避重连
    +-------------------------------------+
```

### 协议约束

- 帧格式: `[0xCAFE 2B][Length 4B BE][XZ压缩的Protobuf Packet]`
- 发送 pipeline: protobuf -> xz_compress(level1) -> frame_encode
- Packet 类型: AUTH_REQ(0), AUTH_RESP(1), DATA_WRITE(6), HEARTBEAT(7)
- 认证后进入 PRODUCING 状态，DATA_WRITE 无 ACK（fire-and-forget）
- msg_id 服务端分配，客户端可填但不保证
- 单帧 payload 不超过 64KB
