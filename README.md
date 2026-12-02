# c_util

从 Redis、memcached、nginx、libevent 等经典开源项目中抽取、重构而来的 C 基础工具库，并基于它实现了一个完整的轻量级发布/订阅消息队列服务端 **mq_server**。

> 把阅读经典源码时沉淀下来的工程模式，重写为可复用、可测试的 C 基础件，再用它们从零驱动一个带存储、加密、认证的网络服务——这是本项目的初衷。

## 项目组成

- **c_core**：零第三方依赖的 C11 基础库——redis ae 风格事件循环（epoll / kqueue 双后端）、红黑树 / 最大堆 / 哈希表等数据结构、原子与读写锁原语、SM4 国密算法、gtest 风格轻量测试框架。
- **mq_server**：基于 c_core 的发布/订阅消息队列——protobuf 协议、WAL 预写日志 + 索引存储、TLS 加密、Token 认证、主备探测、批量拉取与消费堆积检测。
- **工程化**：CMake 构建、clang-format 统一风格、16 项单元 / 集成测试（含端到端）全部通过。

```
c_util/
├── c_core/      # C 基础工具库（零第三方依赖，可独立构建）
│   ├── src/     #   全部模块以 ez_ 为前缀
│   └── test/    #   单元测试
├── mq_server/   # 轻量消息队列服务端
│   ├── src/     #   proto / storage / mq / auth / server / backup / client
│   └── test/    #   单元测试 + 端到端测试
└── ref/         # 源码阅读笔记
```

## c_core —— C 基础工具库

| 模块 | 说明 |
|---|---|
| `ez_event` / `ez_epoll` / `ez_kqueue` | redis ae 风格事件循环：文件事件 + 周期定时事件；Linux 走 epoll，macOS / FreeBSD 走 kqueue（编译期自动选择） |
| `ez_malloc` | redis 风格内存分配封装 |
| `ez_rbtree` | 红黑树 |
| `ez_max_heap` | 最大堆（可作定时器/优先级队列） |
| `ez_hash` | 哈希表 |
| `ez_list` | 双端链表 |
| `ez_atomic` | 基于 GCC 原子内建的原子操作封装 |
| `ez_rwlock` | 读写锁 |
| `ez_net` | TCP socket 封装（监听 / 连接 / 地址工具） |
| `ez_bytebuf` | 字节缓冲区 |
| `ez_log` | 日志组件 |
| `ez_string` / `ez_util` / `ez_daemon` / `ez_macro` | 字符串、通用工具、守护进程化、常用宏 |
| `ez_sm4` | 国密 SM4 加解密实现 |
| `ez_test` | 轻量测试框架：`TEST(Group, Name)` 组织用例，`ASSERT_EQ/NE/GT/GE/LE/LT` 断言族 |

## mq_server —— 轻量发布/订阅消息队列

全部使用 C11 与 c_core 实现，模块划分：

| 模块 | 说明 |
|---|---|
| `mq` | 64K 消息环形缓冲（消费侧零拷贝读取，消息指针在下一轮发布前有效）、按业务主题（symbol）订阅、单调递增消息 ID、批量拉取（单批最多 256 条、按 ID 有序）、消费堆积检测（`mq_min_id`） |
| `proto` | Protobuf 消息定义（`messages.proto`），protoc + protoc-gen-c 生成 C 代码 |
| `protocol` / `pipeline` | 二进制协议编解码、流水线处理、消息 LZMA 压缩 |
| `storage` / `index` / `wal` | 偏移量存储 + 索引 + WAL 预写日志（追加 / 重放 / 截断），支持重启恢复 |
| `session` / `state_machine` | 连接会话管理与状态机驱动的请求处理 |
| `tls` / `tls_client` | 服务端与客户端 TLS 加密传输（OpenSSL） |
| `auth` | 用户配置加载、用户名/密码校验、Token 签发与校验 |
| `ha` | 主备心跳探测与主备判定 |
| `backup` | 备份 |
| `client` | C 客户端（含 TLS） |

## 构建

**环境要求**

- clang（根 `CMakeLists.txt` 已显式指定，如需 gcc 请自行修改）
- CMake ≥ 3.10
- x86_64 CPU（编译参数含 `-mavx2`）
- mq_server 额外依赖：protobuf-c（含 `protoc` 与 `protoc-gen-c` 插件）、OpenSSL、liblzma、pthread；c_core 无任何第三方依赖

**命令**

```bash
git clone https://gitee.com/ezzuodp/c_util.git
cd c_util
cmake -B build
cmake --build build -j
```

产物输出到仓库根目录：`bin/`（全部测试与演示程序）、`lib/`（`libez_c.a` 及 mq_server 各模块静态库）。

c_core 支持独立构建：

```bash
cmake -S c_core -B build && cmake --build build -j
```

## 测试

```bash
cd bin
./string_test && ./rbtree_test && ./sm4_test      # c_core
./mq_test && ./msg_id_test && ./frame_test        # mq / 协议
./index_test && ./storage_test && ./wal_test      # 存储
./session_test && ./state_machine_test && ./pipeline_test
./auth_test && ./client_test && ./xz_test
./e2e_test                                        # 端到端：发布→订阅→存储→恢复全链路
```

16 项测试全部通过；`echo_svr` / `echo_cli` 为基于 c_core 的 echo 演示程序，可用于快速体验事件循环与网络封装。

## 说明

- 本项目为个人源码研究与工程实践：采用“抽取—重构”的方式
- 代码风格与命名（`ez_` 前缀、`AE_` 事件掩码等）保留了这些项目的烙印，不包含其原始代码。
- 欢迎通过 Issue 交流指正；如果对你有帮助，欢迎 Star ⭐
- 致敬 redis / memcached / nginx / libevent 这些优秀的开源项目

## License

[Apache-2.0](./LICENSE)
