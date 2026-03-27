# 消息队列存储服务设计文档

## 1. 概述

### 1.1 项目背景

内部使用的消息队列和存储服务，需要部署在公网环境，支持用户认证。客户端与服务端通信基于二进制Protobuf协议，并使用XZ压缩减少网络传输量。

### 1.2 功能需求

- 消息队列：点对点模式，消费使用时间+股票标的作为消费位点
- 存储服务：本地文件存储，通过文件索引查找
- 支持一次消息多个标的，按时间先后顺序推送
- 流式批量推送模式
- 用户登录认证机制
- 双活高可用架构

### 1.3 非功能需求

- 单台支持1000并发连接
- 压缩优先速度（XZ压缩级别1级）
- 数据顺序写入，通过索引加速查找

---

## 2. 架构设计

### 2.1 整体架构

```
┌─────────────────────────────────────────────────────────────┐
│                      Server                                  │
├─────────────────────────────────────────────────────────────┤
│  ┌─────────┐    ┌─────────────┐    ┌──────────────┐        │
│  │ Network │───▶│   Pipeline  │───▶│   Storage    │        │
│  │  Layer  │    │   (流处理)   │    │   (消息+索引) │        │
│  └─────────┘    └─────────────┘    └──────────────┘        │
│       │                                       ▲             │
│       ▼                                       │             │
│  ┌─────────┐    ┌─────────────┐               │             │
│  │ Session │───▶│  State      │               │             │
│  │ Manager │    │  Machine    │               │             │
│  └─────────┘    └─────────────┘               │             │
│       │                      │               │             │
│       ▼                      ▼               │             │
│  ┌─────────────┐    ┌──────────────┐         │             │
│  │  Auth       │    │  Message     │─────────┘             │
│  │  Module     │    │  Queue       │                       │
│  └─────────────┘    └──────────────┘                       │
│                          │                                   │
│                          ▼                                   │
│                   ┌──────────────┐                           │
│                   │     HA       │                           │
│                   │   Module     │                           │
│                   └──────────────┘                           │
└─────────────────────────────────────────────────────────────┘
```

### 2.2 核心模块

#### 2.2.1 Network Layer（网络层）

基于现有ez_event实现，负责：
- TCP端口监听，accept新连接
- 读写TCP流，解析二进制帧
- 与Session Manager交互

#### 2.2.2 Session Manager（会话管理）

- 管理每个客户端连接的生命周期
- 每个session包含：fd、认证状态、订阅信息、消费位点
- 支持1000并发连接

#### 2.2.3 State Machine（状态机）

```
AUTH ──(登录成功)──▶ SUBSCRIBED ──(订阅成功)──▶ CONSUMING
     │                     │                      │
     └──(登录失败)         └──(取消订阅)          └──(断开)
```

每个状态有对应处理函数，状态转换有明确的事件和动作。

#### 2.2.4 Pipeline（管道式流处理）

```
[接收数据] → [XZ解压] → [Protobuf解析] → [业务处理] → [Protobuf序列化] → [XZ压缩] → [发送]
```

- 每个环节用函数指针抽象
- 支持流式批量处理
- 压缩级别用速度优先（XZ级别1）

#### 2.2.5 Message Queue（消息队列）

- 生产者：存储模块读取后写入队列
- 消费者：session从队列中取消息推送
- 支持时间+标的组合排序
- 一次消息多个标的按时间顺序推送

#### 2.2.6 Storage（本地存储）

```
┌─────────────────────────────────────────┐
│              Storage                    │
├─────────────────────────────────────────┤
│  ┌────────────┐    ┌────────────────┐  │
│  │ Data Files │    │  Index Files   │  │
│  │ (消息数据)  │    │  (标的+时间→    │  │
│  │ 顺序追加    │    │   文件偏移)     │  │
│  └────────────┘    └────────────────┘  │
└─────────────────────────────────────────┘
```

- 数据文件：按时间顺序追加写入，每条消息带时间戳+标的列表
- 索引文件：内存映射+定期落盘，key = 股票标的_时间戳，value = 文件偏移
- 查找时先用索引定位文件偏移，再读取数据

#### 2.2.7 Auth Module（认证模块）

- 用户名/密码验证
- 登录成功后分发session_token

#### 2.2.8 HA Module（高可用模块）

- 双活架构：两节点互为主备
- 心跳检测：每3秒ping一次，超时10秒切换
- 共享存储或数据同步

---

## 3. 通信协议

### 3.1 帧格式

```
┌────────────────────────────────────────┐
│  Magic (2B) │ Length (4B) │  Data (N)  │
└────────────────────────────────────────┘
```

- Magic: 0xCAFE
- Length: 数据部分长度（压缩后）
- Data: XZ压缩后的Protobuf数据

### 3.2 消息类型

| 类型 | 描述 |
|------|------|
| AUTH_REQ | 登录请求 |
| AUTH_RESP | 登录响应 |
| SUB_REQ | 订阅请求 |
| SUB_RESP | 订阅响应 |
| UNSUB_REQ | 取消订阅 |
| DATA_PUSH | 数据推送 |
| HEARTBEAT | 心跳 |

### 3.3 Protobuf消息定义

```proto
message AuthRequest {
    string username = 1;
    string password = 2;
}

message AuthResponse {
    bool success = 1;
    string token = 2;
    string error = 3;
}

message SubscribeRequest {
    int64 start_time = 1;
    repeated string symbols = 2;
}

message SubscribeResponse {
    bool success = 1;
    string error = 2;
}

message DataMessage {
    int64 timestamp = 1;
    repeated string symbols = 2;
    bytes payload = 3;
}

message Heartbeat {
    int64 timestamp = 1;
}
```

---

## 4. 接口设计

### 4.1 消息处理接口

```c
typedef struct handler_s {
    int (*on_packet)(session_t* s, void* msg);
    int (*on_auth)(session_t* s, char* user, char* pass);
    int (*on_subscribe)(session_t* s, int64_t time, char** symbols, int n);
    int (*on_unsubscribe)(session_t* s);
} handler_t;
```

### 4.2 存储接口

```c
typedef struct storage_s {
    int (*append)(char* data, size_t len, int64_t* offset);
    int (*read)(int64_t offset, char* buf, size_t* len);
    int (*index_add)(char* symbol, int64_t time, int64_t offset);
    int (*index_lookup)(char* symbol, int64_t time, int64_t* offset);
} storage_t;
```

---

## 5. 数据流

### 5.1 消费消息流程

1. Client发送订阅请求：{start_time: 1000, symbols: ["AAPL", "TSLA"]}
2. Pipeline解压 → 解析protobuf
3. State Machine检查AUTH状态，通过后调用MQ
4. MQ根据(时间, 标的)从Storage读取：
   - 扫描索引，找到AAPL和TSLA在start_time之后的所有消息
   - 按时间排序合并
5. Pipeline序列化 → 压缩 → 流式推送给Client

---

## 6. 双活方案

- 两节点部署，共享数据目录（NAS或rsync同步）
- 每个节点有VIP，客户端通过VIP访问
- 故障检测：每3秒ping一次，超时10秒切换到备用
- 数据一致性：顺序写 + 检查点

---

## 7. 目录结构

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
│   └── index.c
├── auth/
│   ├── auth.h
│   └── auth.c
├── proto/
│   └── messages.proto
└── CMakeLists.txt
```

---

## 8. 依赖库

- liblzma（XZ压缩）
- protobuf-c
- 现有项目工具库（ez_net, ez_event, ez_bytebuf等）