# 服务端与客户端业务模块代码补齐

## Context

经过全面代码审查，发现服务端和客户端业务模块存在以下缺陷：
1. HA 模块 ping 机制未实现、函数声明缺失、线程资源泄漏
2. TLS 客户端 `ssl_ctx` 内存泄漏
3. 协议缺少 `UNSUB_RESP` 枚举和 `UnsubscribeResponse` 消息
4. 服务端 `handle_unsubscribe` 不发响应、`find_session_by_fd` 死代码
5. 客户端 SDK 仅支持 Producer 模式，缺少 Consumer 订阅功能
6. 客户端重连时阻塞认证会冻结事件循环

所有修改保持向后兼容。

---

## Task 1: 修复 HA 模块 (ha.h / ha.c)

**ha.h** — 添加 `ha_send_ping` 和 `ha_check_timeout` 声明

**ha.c** — 4 项修复：
1. 将 `pong_fd` 绑定端口从 `peer_port + 1` 改为 `peer_port`
2. pong_thread 接收判断从 `HA_PONG` 改为 `HA_PING`（实际收到的是对方发来的 PING）
3. 新增 ping 发送线程 `ha_ping_thread`，周期调用 `ha_send_ping()`
4. `ha_destroy()` 中增加 `pthread_join` 等待两个线程退出

**关键文件**: `src/server/ha.h`, `src/server/ha.c`

## Task 2: 修复 TLS 客户端内存泄漏 (tls.h / tls.c / tls_client.c)

1. **tls.h** — 将 `tls_session_s` 从 opaque typedef 改为完整定义，增加 `SSL_CTX* ssl_ctx` 字段（需要前向声明 `SSL_CTX`，或直接使用 `void*`）
2. **tls.c** — `tls_accept()` 中初始化 `session->ssl_ctx = NULL`；`tls_close()` 中增加 `if (session->ssl_ctx) SSL_CTX_free(session->ssl_ctx)`
3. **tls_client.c** — 删除 mirror struct，存储 `ssl_ctx` 到 `session->ssl_ctx`

**关键文件**: `src/server/tls.h`, `src/server/tls.c`, `src/client/tls_client.c`

## Task 3: 协议扩展 — 添加 UNSUB_RESP

1. **messages.proto** — `PacketType` 添加 `UNSUB_RESP = 8`，新增 `UnsubscribeResponse` message
2. 运行 `protoc-c --c_out=. messages.proto` 重新生成 `messages.pb-c.h` 和 `messages.pb-c.c`
3. **protocol.h** — `packet_type_t` 添加 `PKT_UNSUB_RESP = 8`

**关键文件**: `src/proto/messages.proto`, `src/proto/messages.pb-c.*`, `src/server/protocol.h`

## Task 4: 修复 server.c

1. 删除 `find_session_by_fd` 声明和定义（死代码）
2. `handle_unsubscribe` 增加 `UnsubscribeResponse` 响应发送（需调整 free_unpacked 位置）
3. `send_response` 添加 TODO 注释说明阻塞写的限制

**关键文件**: `src/server/server.c`

## Task 5: 扩展客户端 Consumer 模式

**client.h**:
- `mq_client_config_s` 添加 `char* role` 字段（NULL 默认 producer）
- 新增 `mq_client_subscribe()` / `mq_client_unsubscribe()` API
- 新增 `mq_client_get_last_msg_id()` 查询消费位点

**client.c**:
- `cli_state_t` 添加 `CLI_CONSUMING`
- `client_send_auth` 使用 `config.role` 而非硬编码
- 认证成功/重连后根据 role 设置 CLI_PRODUCING 或 CLI_CONSUMING
- `mq_client_run` / `mq_client_is_connected` 支持双角色
- `client_read_handler` 显式处理 `PKT_DATA_PUSH`（解析 msg_id 跟踪 + 透传回调）
- `struct mq_client_s` 添加 `last_msg_id_ts` / `last_msg_id_seq` 字段
- 实现 `mq_client_subscribe` / `mq_client_unsubscribe`

**关键文件**: `src/client/client.h`, `src/client/client.c`

## Task 6: 修复重连阻塞问题

`client_reconnect_timer` 中 auth 之前设置 fd 为阻塞模式，auth 之后恢复非阻塞。需添加 `#include <fcntl.h>`。

**关键文件**: `src/client/client.c`

## Task 7: 构建与测试验证

1. `cmake .. && make -j$(nproc)` 全量编译
2. 运行所有 `bin/*_test` 确保现有测试通过
3. 检查无编译警告（-Wall -Wextra）

---

## Verification

- `cd build && cmake .. && make -j$(nproc)` 编译通过无错误
- 所有 17 个测试程序运行通过
- 无新增编译警告
