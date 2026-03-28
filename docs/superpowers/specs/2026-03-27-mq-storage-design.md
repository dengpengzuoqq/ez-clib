# 消息队列存储服务设计文档

## 1. 概述

### 1.1 项目背景

内部使用的消息队列和存储服务，需要部署在公网环境，支持用户认证。客户端与服务端通信基于二进制Protobuf协议，使用TLS传输层加密，并使用XZ压缩减少网络传输量。支持外部数据源通过网络推送实时逐笔订单和成交数据。

### 1.2 功能需求

- 消息队列：点对点模式，消费使用全局唯一消息ID（msg_id）作为消费位点
- 存储服务：本地文件存储，通过文件索引查找，数据永不删除
- 支持一次消息多个标的，按时间窗口批量收集后按msg_id全局排序推送
- 流式批量推送模式
- 用户登录认证机制，支持生产者/消费者角色区分
- 双活高可用架构（共享存储 NAS/NFS）
- 支持手动触发数据备份到 MinIO 对象存储
- 断线增量续传：客户端携带 last_msg_id，服务端从该位点继续推送
- 动态订阅：支持追加和取消单个标的

### 1.3 非功能需求

- 单台支持1000并发连接
- 压缩优先速度（XZ压缩级别1级）
- 数据顺序写入，通过索引加速查找
- 多线程 Reactor 主从并发模型
- TLS 传输层加密
- WAL 保障索引崩溃恢复

---

## 2. 架构设计

### 2.1 整体架构

```
┌──────────────────────────────────────────────────────────────────┐
│                          Server                                   │
├──────────────────────────────────────────────────────────────────┤
│  ┌──────────┐    ┌─────────────┐    ┌──────────────┐           │
│  │ Network  │───▶│   Pipeline  │───▶│   Storage    │           │
│  │  Layer   │    │   (流处理)   │    │   (消息+索引) │           │
│  │ (TLS)    │    │             │    │              │           │
│  └──────────┘    └─────────────┘    └──────┬───────┘           │
│       │                                       │                  │
│       ▼                                       │                  │
│  ┌──────────┐    ┌─────────────┐               │                  │
│  │ Session  │───▶│  State      │               │                  │
│  │ Manager  │    │  Machine    │               │                  │
│  └──────────┘    └─────────────┘               │                  │
│       │                      │                 │                  │
│       ▼                      ▼                 │                  │
│  ┌─────────────┐    ┌──────────────┐           │                  │
│  │  Auth       │    │  Message     │───────────┘                  │
│  │  Module     │    │  Queue       │                              │
│  │ (角色区分)   │    │  (时间窗口    │                              │
│  └─────────────┘    │   批量排序)   │                              │
│                      └──────────────┘                              │
│                          │                                         │
│                          ▼                                         │
│                   ┌──────────────┐    ┌──────────────┐            │
│                   │     HA       │    │    Backup    │            │
│                   │   Module     │    │    Module    │            │
│                   │  (共享存储)   │    │  (MinIO)    │            │
│                   └──────────────┘    └──────────────┘            │
└──────────────────────────────────────────────────────────────────┘
```

### 2.2 核心模块

#### 2.2.1 Network Layer（网络层）

基于现有 ez_event 实现，多线程 Reactor 主从模式：
- 主线程：TCP 端口监听，accept 新连接，分发到 worker 线程
- Worker 线程：处理已分发连接的 I/O 读写，解析二进制帧
- 集成 TLS（OpenSSL / mbedTLS），底层透明加解密
- 与 Session Manager 交互

#### 2.2.2 Session Manager（会话管理）

- 管理每个客户端连接的生命周期
- 每个 session 包含：fd、TLS 会话、认证状态、角色（producer/consumer）、订阅信息、消费位点（last_msg_id）
- 支持 1000 并发连接

#### 2.2.3 State Machine（状态机）

```
AUTH ──(登录成功)──▶ SUBSCRIBED ──(订阅成功)──▶ CONSUMING
     │                     │                      │
     └──(登录失败)         └──(取消全部订阅)      └──(断开)

PRODUCER_AUTH ──(认证成功)──▶ PRODUCING
         │
         └──(认证失败)
```

每个状态有对应处理函数，状态转换有明确的事件和动作。生产者走独立的状态路径。

#### 2.2.4 Pipeline（管道式流处理）

```
[接收数据] → [TLS解密] → [XZ解压] → [Protobuf解析] → [业务处理] → [Protobuf序列化] → [XZ压缩] → [TLS加密] → [发送]
```

- 每个环节用函数指针抽象
- 支持流式批量处理
- 压缩级别用速度优先（XZ 级别 1）
- TLS 加解密在底层透明处理

#### 2.2.5 Message Queue（消息队列）

- 生产者：外部数据源写入后，分配 msg_id，写入存储并进入队列
- 消费者：session 从队列中取消息推送
- 时间窗口批量收集（如 10ms 窗口），窗口内按 msg_id 全局排序后统一推送
- 一次消息多个标的按 msg_id 顺序推送

#### 2.2.6 Storage（本地存储）

```
┌─────────────────────────────────────────────────┐
│                   Storage                        │
├─────────────────────────────────────────────────┤
│  ┌────────────┐  ┌────────────┐  ┌───────────┐ │
│  │ Data Files │  │  Index     │  │    WAL    │ │
│  │ (消息数据)  │  │  Files     │  │ (预写日志) │ │
│  │ 顺序追加    │  │(内存映射    │  │           │ │
│  │ 永不删除    │  │ +定期落盘)  │  │           │ │
│  └────────────┘  └────────────┘  └───────────┘ │
└─────────────────────────────────────────────────┘
```

- 数据文件：按时间顺序追加写入，每条消息带 msg_id + 时间戳 + 标的列表 + 数据类型 + payload，永不删除
- 索引文件：内存映射 + 定期落盘，key = 股票标的 + msg_id，value = 文件偏移
- WAL：索引变更先写 WAL，崩溃后从 WAL 恢复索引，保证索引不丢
- 查找时先用索引定位文件偏移，再读取数据

#### 2.2.7 Auth Module（认证模块）

- 用户名/密码验证（TLS 传输层加密保护）
- 登录成功后分发 session_token
- 角色区分：producer（数据写入）/ consumer（数据消费）
- 生产者和消费者共用认证体系，通过 role 字段区分权限

#### 2.2.8 HA Module（高可用模块）

- 双活架构：两节点互为主备
- 共享存储 NAS/NFS，两个节点挂载同一块网络存储
- 心跳检测：每 3 秒 ping 一次，超时 10 秒切换
- 每个节点有 VIP，客户端通过 VIP 访问

#### 2.2.9 Backup Module（备份模块）

- 手动触发：提供管理命令/接口，运维人员按需触发
- 备份目标：MinIO 对象存储（自建，兼容 S3 协议）
- 备份策略：将 N 天前的数据文件上传到 MinIO

---

## 3. 消息ID设计

### 3.1 msg_id 结构

```c
typedef struct msg_id_s {
    int64_t timestamp;   // 时间戳（毫秒）
    int64_t sequence;    // 同一时间戳内的自增序列号
} msg_id_t;              // 共 16 字节
```

- 单调递增，天然有序
- 比较规则：先比 timestamp，再比 sequence
- 作为统一的消费位点，客户端本地持久化 last_msg_id
- 断线重连时客户端携带 last_msg_id，服务端从该位点继续推送

---

## 4. 通信协议

### 4.1 帧格式

```
┌────────────────────────────────────────┐
│  Magic (2B) │ Length (4B) │  Data (N)  │
└────────────────────────────────────────┘
```

- Magic: 0xCAFE
- Length: 数据部分长度（压缩后）
- Data: XZ 压缩后的 Protobuf 数据
- 整个帧在 TLS 层之上传输

### 4.2 消息类型

| 类型 | 描述 |
|------|------|
| AUTH_REQ | 登录请求（携带 role 字段） |
| AUTH_RESP | 登录响应 |
| SUB_REQ | 订阅请求（追加标的） |
| SUB_RESP | 订阅响应 |
| UNSUB_REQ | 取消订阅（携带具体标的列表） |
| DATA_PUSH | 数据推送（服务端→客户端） |
| DATA_WRITE | 数据写入（生产者→服务端） |
| HEARTBEAT | 心跳 |

### 4.3 Protobuf 消息定义

```proto
// ========== 认证 ==========

message AuthRequest {
    string username = 1;
    string password = 2;
    string role = 3;       // "producer" | "consumer"
}

message AuthResponse {
    bool success = 1;
    string token = 2;
    string error = 3;
}

// ========== 订阅 ==========

message SubscribeRequest {
    msg_id last_msg_id = 1;     // 断线续传位点，首次订阅时为 0
    repeated string symbols = 2; // 订阅的标的列表
}

message SubscribeResponse {
    bool success = 1;
    string error = 2;
}

message UnsubscribeRequest {
    repeated string symbols = 1; // 要取消的标的列表
}

// ========== 数据 ==========

message DataMessage {
    msg_id id = 1;               // 全局唯一消息ID
    int64 timestamp = 2;          // 时间戳（毫秒）
    repeated string symbols = 3;  // 关联标的列表
    DataType data_type = 4;       // 数据类型：逐笔成交 or 逐笔委托
    bytes payload = 5;            // 序列化后的行情数据
}

enum DataType {
    TRADE = 0;       // 逐笔成交
    ORDER = 1;       // 逐笔委托
}

// 逐笔成交数据
message TradeData {
    double price = 1;           // 成交价
    int64 volume = 2;           // 成交量
    TradeDirection direction = 3; // 买卖方向
    int64 trade_time = 4;       // 成交时间
}

enum TradeDirection {
    BUY = 0;
    SELL = 1;
}

// 逐笔委托数据
message OrderData {
    double price = 1;           // 委托价
    int64 volume = 2;           // 委托量
    OrderType order_type = 3;   // 订单类型
    OrderDirection direction = 4; // 买卖方向
    int64 order_time = 5;       // 委托时间
    bool is_cancel = 6;         // 是否撤单
}

enum OrderType {
    LIMIT = 0;       // 限价单
    MARKET = 1;      // 市价单
}

enum OrderDirection {
    BID = 0;         // 买入
    ASK = 1;         // 卖出
}

// ========== 消息ID ==========

message msg_id {
    int64 timestamp = 1;   // 时间戳（毫秒）
    int64 sequence = 2;    // 自增序列号
}

// ========== 心跳 ==========

message Heartbeat {
    int64 timestamp = 1;
}
```

---

## 5. 接口设计

### 5.1 消息处理接口

```c
typedef struct handler_s {
    int (*on_packet)(session_t* s, void* msg);
    int (*on_auth)(session_t* s, char* user, char* pass, char* role);
    int (*on_subscribe)(session_t* s, msg_id_t* last_id, char** symbols, int n);
    int (*on_unsubscribe)(session_t* s, char** symbols, int n);
    int (*on_data_write)(session_t* s, DataMessage* msg);
} handler_t;
```

### 5.2 存储接口

```c
typedef struct storage_s {
    int (*append)(char* data, size_t len, msg_id_t* id);
    int (*read)(msg_id_t* id, char* buf, size_t* len);
    int (*read_after)(msg_id_t* id, char** symbols, int n, storage_cursor_t** cursor);
    int (*index_add)(char* symbol, msg_id_t* id, int64_t offset);
    int (*index_lookup)(char* symbol, msg_id_t* id, int64_t* offset);
    int (*wal_append)(void* entry, size_t len);
    int (*wal_replay)();
} storage_t;
```

### 5.3 备份接口

```c
typedef struct backup_s {
    int (*trigger)(int days_before);   // 触发备份，将 N 天前的文件上传到 MinIO
    int (*status)();                   // 查看备份状态
} backup_t;
```

---

## 6. 数据流

### 6.1 数据写入流程（生产者）

1. 数据源建立 TLS 连接，发送 AUTH_REQ（role = "producer"）
2. Pipeline: TLS 解密 → XZ 解压 → Protobuf 解析
3. State Machine 检查 PRODUCER_AUTH 状态，通过后进入 PRODUCING
4. 数据源发送 DATA_WRITE（逐笔成交/委托数据）
5. 服务端分配 msg_id（timestamp + sequence）
6. 写入 Data Files（追加）
7. WAL 记录索引变更
8. 索引更新（内存映射）
9. 消息进入 MQ，分发到订阅该标的的消费者 session

### 6.2 数据消费流程（消费者）

1. Client 发送 AUTH_REQ（role = "consumer"）
2. 发送订阅请求 SUB_REQ：{last_msg_id: {ts, seq}, symbols: ["AAPL", "TSLA"]}
3. Pipeline: TLS 解密 → XZ 解压 → Protobuf 解析
4. State Machine 检查 AUTH 状态，通过后进入 SUBSCRIBED → CONSUMING
5. MQ 根据 last_msg_id 从 Storage 读取：
   - 遍历订阅标的的索引，找到 msg_id > last_msg_id 的所有消息
   - 时间窗口（10ms）批量收集
   - 窗口内按 msg_id 全局排序
6. Pipeline: Protobuf 序列化 → XZ 压缩 → TLS 加密 → 流式推送给 Client

### 6.3 断线续传流程

1. Client 检测到连接断开，本地保存当前消费位点 last_msg_id
2. Client 重新建立 TLS 连接，重新认证
3. Client 发送 SUB_REQ，携带保存的 last_msg_id 和订阅标的列表
4. 服务端从 last_msg_id 之后继续推送未消费的数据
5. 支持动态追加/取消标的：发 SUB_REQ 追加，发 UNSUB_REQ 取消具体标的

---

## 7. 双活方案

- 两节点部署，共享 NAS/NFS 数据目录，写入天然同步
- 每个节点有 VIP，客户端通过 VIP 访问
- 故障检测：每 3 秒 ping 一次，超时 10 秒切换到备用节点
- 数据一致性：顺序写 + WAL + 检查点

---

## 8. 目录结构

```
src/
├── server/
│   ├── server.h
│   ├── server.c
│   ├── session.h
│   ├── session.c
│   ├── state_machine.h
│   ├── state_machine.c
│   ├── pipeline.h
│   ├── pipeline.c
│   ├── protocol.h
│   └── protocol.c
├── mq/
│   ├── mq.h
│   ├── mq.c
├── storage/
│   ├── storage.h
│   ├── storage.c
│   ├── index.h
│   ├── index.c
│   ├── wal.h
│   └── wal.c
├── auth/
│   ├── auth.h
│   └── auth.c
├── backup/
│   ├── backup.h
│   ├── backup.c
├── proto/
│   └── messages.proto
└── CMakeLists.txt
```

---

## 9. 依赖库

- liblzma（XZ 压缩）
- protobuf-c（Protobuf C 实现）
- OpenSSL / mbedTLS（TLS 传输层加密）
- MinIO C SDK（对象存储备份）
- 现有项目工具库（ez_net, ez_event, ez_bytebuf 等）
