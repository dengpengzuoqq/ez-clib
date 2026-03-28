# 消息队列存储服务 — 需求确认记录

> 基于 `docs/superpowers/specs/2026-03-27-mq-storage-design.md` 设计文档的需求确认。
> 确认日期：2026-03-28

---

## 1. 项目定位与核心需求

| 项目 | 确认方案 |
|------|---------|
| 数据内容 | 实时逐笔成交 + 逐笔委托，用类型标识区分 |
| 消息 ID | 16 字节，`int64_t timestamp` + `int64_t sequence`，单调递增 |
| 通信协议 | 二进制帧（Magic 0xCAFE + Length + Data），Data = XZ 压缩后的 Protobuf |
| 传输安全 | TLS 传输层加密，服务端需集成 OpenSSL/mbedTLS |
| 并发模型 | 多线程 Reactor（主从模式），主线程 accept，worker 线程处理连接 |
| 认证体系 | TLS + 用户名密码 + token 机制，生产者和消费者共用，角色字段区分 |
| 协议复用 | 生产者和消费者使用同一套协议，新增 `DATA_WRITE` 消息类型 |
| 数据保留 | 永不删除，支持手动触发备份到 MinIO 对象存储 |

---

## 2. 消费模型与订阅机制

| 项目 | 确认方案 |
|------|---------|
| 消费位点 | 全局唯一 msg_id（16 字节），客户端本地持久化 |
| 断线重连 | 增量续传，客户端携带 last_msg_id，服务端从该位点继续推送 |
| 动态订阅 | 支持追加新标的和取消已有标的，UNSUB_REQ 携带具体标的列表 |
| 推送排序 | 时间窗口（如 10ms）批量收集 → 按 msg_id 全局排序 → 统一推送 |
| 状态机 | AUTH → SUBSCRIBED → CONSUMING，每个状态有对应处理函数 |

---

## 3. 存储与可靠性

| 项目 | 确认方案 |
|------|---------|
| 数据文件 | 按时间顺序追加写入，永不删除 |
| 索引结构 | 内存映射 + 定期落盘，key = 标的_时间戳，value = 文件偏移 |
| 索引恢复 | WAL（预写日志），索引变更先写 WAL，崩溃后从 WAL 恢复 |
| 并发连接 | 单台支持 1000 并发 |
| 压缩级别 | XZ 级别 1（速度优先） |
| 高可用 | 双活架构，共享存储（NAS/NFS），VIP 访问，心跳检测（3s ping，10s 超时切换） |

---

## 4. 相比原设计文档的变更项

### 4.1 新增

| 变更项 | 说明 |
|--------|------|
| 消息 ID 结构 | 新增 `msg_id_t`（timestamp + sequence），16 字节，作为统一消费位点 |
| DATA_WRITE 消息类型 | 生产者写入数据专用的消息类型 |
| 时间窗口批量推送 | 窗口内收集多标的消息，按 msg_id 全局排序后统一推送 |
| WAL 模块 | 预写日志，保障索引崩溃恢复 |
| 备份模块 | 手动触发的 MinIO 备份接口/管理命令 |

### 4.2 修改

| 变更项 | 原设计 | 修改后 |
|--------|--------|--------|
| DataMessage.payload | 未定义 | 细化为逐笔成交/委托的具体字段，含类型标识 |
| AuthRequest/Response | 无角色字段 | 新增 role 字段区分生产者/消费者 |
| UNSUB_REQ | 取消订阅（语义模糊） | 携带具体标的列表，支持单个取消 |
| Network Layer | 纯 TCP | 集成 TLS，底层透明加解密 |
| 数据源写入 | 未明确 | 外部数据源通过同一协议写入，需认证并带生产者角色 |
| 索引恢复 | 内存映射+定期落盘 | 新增 WAL，崩溃后从 WAL 恢复索引 |
| 断线重连 | 未定义 | 增量续传，客户端携带 last_msg_id |
| 数据保留 | 未定义 | 永不删除，支持手动备份到 MinIO |

---

## 5. 消息 ID 详细设计

```c
typedef struct msg_id_s {
    int64_t timestamp;   // 时间戳（毫秒）
    int64_t sequence;    // 同一时间戳内的自增序列号
} msg_id_t;              // 共 16 字节

// 比较规则：先比 timestamp，再比 sequence，天然有序
```

---

## 6. 认证与角色

```proto
message AuthRequest {
    string username = 1;
    string password = 2;
    string role = 3;     // "producer" | "consumer"
}

message AuthResponse {
    bool success = 1;
    string token = 2;
    string error = 3;
}
```

---

## 7. 数据源写入流程

```
数据源 → TLS连接 → Protobuf(DATA_WRITE) → XZ压缩 → 帧封装 → 服务端
服务端 → 帧解析 → XZ解压 → Protobuf解析 → 角色校验(producer) → 分配msg_id → Storage写入 → MQ分发
```
