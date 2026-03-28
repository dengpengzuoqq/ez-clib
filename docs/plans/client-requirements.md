# MQ Producer Client 需求分析

## 1. 功能需求

### 1.1 连接管理

| ID | 功能 | 说明 |
|----|------|------|
| F-01 | TCP 连接 | `ez_net_tcp_connect(addr, port)` |
| F-02 | TLS 连接 | 服务端配置证书时，客户端需完成 TLS 握手 |
| F-03 | socket 选项 | `ez_net_set_non_block` + `ez_net_tcp_enable_nodelay` |
| F-04 | 连接关闭 | TLS: `tls_close`; TCP: `ez_net_close_socket` |

### 1.2 认证 (AUTH_REQ)

| ID | 功能 | 说明 |
|----|------|------|
| F-10 | 发送认证 | 连接后立即发送 `AUTH_REQ`，role="producer" |
| F-11 | 消息格式 | `AuthRequest{username, password, role}` (protobuf) |
| F-12 | 接收响应 | 等待 `PKT_AUTH_RESP`，检查 `success` 字段 |
| F-13 | 认证成功 | 保存 token，进入 PRODUCING 状态 |
| F-14 | 认证失败 | 记录 error，不可发送数据 |
| F-15 | 认证超时 | 超时未响应则断开重连 |

### 1.3 数据写入 (DATA_WRITE)

| ID | 功能 | 说明 |
|----|------|------|
| F-20 | 发送逐笔成交 | `DataMessage{data_type=TRADE, payload=<TradeData>}` |
| F-21 | 发送逐笔委托 | `DataMessage{data_type=ORDER, payload=<OrderData>}` |
| F-22 | msg_id | 客户端可填写 `MsgId`，服务端会覆盖（`storage_append` 重新分配） |
| F-23 | symbols | `repeated string symbols`，关联标的列表 |
| F-24 | payload | `bytes`，序列化后的 `TradeData` 或 `OrderData` |
| F-25 | 无 ACK | 服务端不返回确认，fire-and-forget 模式 |
| F-26 | 状态校验 | 仅 `STATE_PRODUCING` 时服务端处理 DATA_WRITE |

**TradeData**: `price(double) volume(int64) direction(int32: 0=BUY,1=SELL) trade_time(int64 微秒)`
**OrderData**: `price(double) volume(int64) order_type(int32: 0=LIMIT,1=MARKET) direction(int32: 0=BID,1=ASK) order_time(int64 微秒) is_cancel(bool)`

### 1.4 心跳

| ID | 功能 | 说明 |
|----|------|------|
| F-30 | 服务端推送 | 每 30s 推送 `PKT_HEARTBEAT` |
| F-31 | 超时检测 | 90s 无心跳视为断开 |
| F-32 | 心跳回复 | 收到后回复 `PKT_HEARTBEAT` |

### 1.5 断线重连

| ID | 功能 | 说明 |
|----|------|------|
| F-40 | 自动重连 | 检测断开后自动重连 |
| F-41 | 重新认证 | 重连后重新 AUTH_REQ |
| F-42 | 退避策略 | 指数退避，初始 1s，上限 30s |
| F-43 | 断线缓冲 | 断线期间数据本地缓冲，重连后补发 |

## 2. 非功能需求

| ID | 需求 | 说明 |
|----|------|------|
| NF-01 | 高吞吐 | 支持每秒数千条写入 |
| NF-02 | 低延迟 | 编码+传输毫秒级 |
| NF-03 | TCP_NODELAY | 禁用 Nagle 算法 |
| NF-10 | 数据零丢失 | 断线缓冲+补发 |
| NF-20 | 线程安全 | 多线程可并发调用写入 API |
| NF-30 | 缓冲区上限 | 断线缓冲设置容量上限 |
| NF-31 | 单连接 | 仅需 1 个 TCP/TLS fd |

## 3. 协议约束

### 帧格式
```
[Magic: 2B BE = 0xCAFE] [Length: 4B BE] [Data: NB = XZ压缩后的Protobuf Packet]
```

### Pipeline
```
发送: protobuf body -> packet_encode -> xz_compress(level1) -> frame_encode
接收: frame_decode -> xz_decompress -> packet_decode -> type + body
```

### Packet 类型（Producer 使用的）
| 值 | 常量 | 方向 |
|----|------|------|
| 0 | PKT_AUTH_REQ | 客户端->服务端 |
| 1 | PKT_AUTH_RESP | 服务端->客户端 |
| 6 | PKT_DATA_WRITE | 客户端->服务端 |
| 7 | PKT_HEARTBEAT | 双向 |

### 状态路径
```
INIT -> AUTH_REQ(role=producer,成功) -> PRODUCING
INIT -> AUTH_REQ(失败) -> 断开
PRODUCING -> DATA_WRITE -> 无响应(fire-and-forget)
```

### 服务端限制
- MAX_CLIENTS = 1024
- 解码缓冲区 64KB（客户端单帧 payload 不应超过 64KB）
- msg_id 服务端分配（ustime 微秒 + 自增序列号）

## 4. 使用场景

### 主场景：行情网关嵌入
```
交易所行情 -> 行情网关 -> Producer Client -> MQ Server
```
客户端作为 C 库嵌入行情网关，多线程并发写入，I/O 线程负责连接管理和发送。

### 次场景：独立数据采集
独立程序从文件/接口读取数据，批量写入 MQ，用于数据迁移或测试。
