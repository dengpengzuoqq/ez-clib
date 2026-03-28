# MQ Storage Server Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Build a message queue storage server with TLS encryption, Protobuf + XZ pipeline, WAL-backed index, time-window batch push, and MinIO backup support.

**Architecture:** Multi-threaded Reactor (master-slave) TCP server. Main thread accepts connections and dispatches to worker threads. Each worker runs an event loop processing Protocol frames → Pipeline (TLS/XZ/Protobuf) → State Machine → MQ → Storage. Storage uses append-only data files + in-memory index with WAL for crash recovery.

**Tech Stack:** C11, CMake, protobuf-c, liblzma, OpenSSL, MinIO C SDK, existing ez_cutil library (ez_event, ez_net, ez_bytebuf, ez_hash, ez_list, ez_rbtree, ez_rwlock, ez_test)

**Design Doc:** `docs/superpowers/specs/2026-03-27-mq-storage-design.md`
**Requirements:** `docs/plans/2026-03-28-mq-storage-requirements.md`

---

## Phase 1: Project Skeleton & Protobuf

### Task 1: Create directory structure and CMakeLists

**Files:**
- Create: `src/server/CMakeLists.txt`
- Create: `src/storage/CMakeLists.txt`
- Create: `src/mq/CMakeLists.txt`
- Create: `src/auth/CMakeLists.txt`
- Create: `src/backup/CMakeLists.txt`
- Create: `src/proto/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`

**Step 1: Create all module directories**

```bash
mkdir -p src/server src/storage src/mq src/auth src/backup src/proto
```

**Step 2: Create `src/proto/messages.proto`**

```proto
syntax = "proto3";

package mq;

// ========== 消息ID ==========

message MsgId {
    int64 timestamp = 1;   // 时间戳（毫秒）
    int64 sequence = 2;    // 自增序列号
}

// ========== 消息类型枚举 ==========

enum PacketType {
    AUTH_REQ = 0;
    AUTH_RESP = 1;
    SUB_REQ = 2;
    SUB_RESP = 3;
    UNSUB_REQ = 4;
    DATA_PUSH = 5;
    DATA_WRITE = 6;
    HEARTBEAT = 7;
}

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
    MsgId last_msg_id = 1;      // 断线续传位点，首次订阅时全为 0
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

enum DataType {
    TRADE = 0;       // 逐笔成交
    ORDER = 1;       // 逐笔委托
}

message DataMessage {
    MsgId id = 1;               // 全局唯一消息ID
    int64 timestamp = 2;          // 时间戳（毫秒）
    repeated string symbols = 3;  // 关联标的列表
    DataType data_type = 4;       // 数据类型
    bytes payload = 5;            // 序列化后的行情数据
}

// 逐笔成交数据
message TradeData {
    double price = 1;           // 成交价
    int64 volume = 2;           // 成交量
    int32 direction = 3;        // 买卖方向: 0=BUY, 1=SELL
    int64 trade_time = 4;       // 成交时间
}

// 逐笔委托数据
message OrderData {
    double price = 1;           // 委托价
    int64 volume = 2;           // 委托量
    int32 order_type = 3;       // 订单类型: 0=LIMIT, 1=MARKET
    int32 direction = 4;        // 买卖方向: 0=BID, 1=ASK
    int64 order_time = 5;       // 委托时间
    bool is_cancel = 6;         // 是否撤单
}

// ========== 心跳 ==========

message Heartbeat {
    int64 timestamp = 1;
}

// ========== 外层封装 ==========

message Packet {
    PacketType type = 1;
    bytes body = 2;  // 对应消息类型的序列化数据
}
```

**Step 3: Create `src/proto/CMakeLists.txt`**

```cmake
find_program(PROTOC protoc)
find_program(GRPC_C_PLUGIN grpc_c_plugin)

# Generate C code from .proto
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/messages.pb-c.c ${CMAKE_CURRENT_SOURCE_DIR}/messages.pb-c.h
    COMMAND ${PROTOC} --c_out=${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/messages.proto
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/messages.proto
    COMMENT "Generating Protobuf C code"
)

add_library(mq_proto STATIC messages.pb-c.c)
target_include_directories(mq_proto PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mq_proto protobuf-c)
set_target_properties(mq_proto PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_proto PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
```

**Step 4: Create stub header files for all modules**

Create empty header files so modules can reference each other:

`src/server/server.h`, `src/server/session.h`, `src/server/state_machine.h`, `src/server/pipeline.h`, `src/server/protocol.h`
`src/storage/storage.h`, `src/storage/index.h`, `src/storage/wal.h`
`src/mq/mq.h`
`src/auth/auth.h`
`src/backup/backup.h`

Each header with basic include guard. Example `src/server/protocol.h`:

```c
#ifndef MQ_PROTOCOL_H
#define MQ_PROTOCOL_H

#include <stdint.h>

#define FRAME_MAGIC 0xCAFE

typedef struct frame_header_s {
    uint16_t magic;
    uint32_t length;
} __attribute__((packed)) frame_header_t;

#endif // MQ_PROTOCOL_H
```

**Step 5: Update `src/CMakeLists.txt` to add all subdirectories**

Add before the library target:
```cmake
ADD_SUBDIRECTORY(proto)
ADD_SUBDIRECTORY(storage)
ADD_SUBDIRECTORY(mq)
ADD_SUBDIRECTORY(auth)
ADD_SUBDIRECTORY(server)
ADD_SUBDIRECTORY(backup)
```

**Step 6: Verify build compiles**

Run: `cd build && cmake .. && make`
Expected: Protobuf C code generated, all stub headers compile cleanly.

**Step 7: Commit**

```bash
git add src/proto/messages.proto src/proto/CMakeLists.txt src/server/ src/storage/ src/mq/ src/auth/ src/backup/ src/CMakeLists.txt
git commit -m "feat: add project skeleton and protobuf definitions"
```

---

### Task 2: Install system dependencies and verify Protobuf build

**Files:**
- None (environment setup)

**Step 1: Install required packages**

```bash
sudo apt-get install -y libprotobuf-c-dev protobuf-c-compiler liblzma-dev libssl-dev
```

**Step 2: Verify protobuf-c compiler works**

```bash
protoc-c --version
```
Expected: `libprotoc-c ...`

**Step 3: Verify build**

```bash
cd build && cmake .. && make
```

---

## Phase 2: msg_id & Protocol Frame

### Task 3: Implement msg_id type and operations

**Files:**
- Create: `src/server/protocol.h` (update)
- Create: `src/server/protocol.c`
- Create: `test/msg_id_test.c`
- Modify: `test/CMakeLists.txt`

**Step 1: Write the failing test**

Create `test/msg_id_test.c`:

```c
#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/protocol.h"

TEST(msg_id, compare) {
    msg_id_t a = {1000, 1};
    msg_id_t b = {1000, 2};
    msg_id_t c = {2000, 0};

    // same timestamp, different sequence
    ASSERT_EQ(msg_id_cmp(&a, &b), -1);
    ASSERT_EQ(msg_id_cmp(&b, &a), 1);
    ASSERT_EQ(msg_id_cmp(&a, &a), 0);

    // different timestamp
    ASSERT_EQ(msg_id_cmp(&a, &c), -1);
    ASSERT_EQ(msg_id_cmp(&c, &a), 1);
}

TEST(msg_id, is_zero) {
    msg_id_t zero = {0, 0};
    msg_id_t non_zero = {1000, 0};

    ASSERT_EQ(msg_id_is_zero(&zero), 1);
    ASSERT_EQ(msg_id_is_zero(&non_zero), 0);
}

TEST(msg_id, assign) {
    msg_id_t id;
    msg_id_assign(&id, 1000, 5);
    ASSERT_EQ(id.timestamp, 1000);
    ASSERT_EQ(id.sequence, 5);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(msg_id, compare);
    SUITE_ADD_TEST(msg_id, is_zero);
    SUITE_ADD_TEST(msg_id, assign);
    run_default_suite();
    return 0;
}
```

**Step 2: Run test to verify it fails**

```bash
cd build && make msg_id_test 2>&1 | head -5
```
Expected: Compilation error — `msg_id_t` not defined.

**Step 3: Implement msg_id in `src/server/protocol.h`**

```c
#ifndef MQ_PROTOCOL_H
#define MQ_PROTOCOL_H

#include <stdint.h>
#include <string.h>

// ========== 消息ID ==========
typedef struct msg_id_s {
    int64_t timestamp;   // 时间戳（毫秒）
    int64_t sequence;    // 同一时间戳内的自增序列号
} msg_id_t;              // 共 16 字节

// 比较函数: 返回 -1, 0, 1
static inline int msg_id_cmp(const msg_id_t* a, const msg_id_t* b) {
    if (a->timestamp < b->timestamp) return -1;
    if (a->timestamp > b->timestamp) return 1;
    if (a->sequence < b->sequence) return -1;
    if (a->sequence > b->sequence) return 1;
    return 0;
}

static inline int msg_id_is_zero(const msg_id_t* id) {
    return id->timestamp == 0 && id->sequence == 0;
}

static inline void msg_id_assign(msg_id_t* id, int64_t ts, int64_t seq) {
    id->timestamp = ts;
    id->sequence = seq;
}

// ========== 帧格式 ==========
#define FRAME_MAGIC 0xCAFE

typedef struct frame_header_s {
    uint16_t magic;
    uint32_t length;
} __attribute__((packed)) frame_header_t;

#define FRAME_HEADER_SIZE sizeof(frame_header_t)

// ========== 消息类型 ==========
typedef enum {
    PKT_AUTH_REQ = 0,
    PKT_AUTH_RESP = 1,
    PKT_SUB_REQ = 2,
    PKT_SUB_RESP = 3,
    PKT_UNSUB_REQ = 4,
    PKT_DATA_PUSH = 5,
    PKT_DATA_WRITE = 6,
    PKT_HEARTBEAT = 7,
} packet_type_t;

#endif // MQ_PROTOCOL_H
```

**Step 4: Implement `src/server/protocol.c`**

```c
#include "server/protocol.h"
```

(Minimal file, all functions are inline in header for now.)

**Step 5: Update `test/CMakeLists.txt` — add msg_id_test**

```cmake
add_executable(msg_id_test msg_id_test.c)
target_link_libraries(msg_id_test ez_cutil_static)
target_include_directories(msg_id_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(msg_id_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(msg_id_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")
```

**Step 6: Run test to verify it passes**

```bash
cd build && make msg_id_test && bin/msg_id_test
```
Expected: All tests pass.

**Step 7: Commit**

```bash
git add src/server/protocol.h src/server/protocol.c test/msg_id_test.c test/CMakeLists.txt
git commit -m "feat: implement msg_id type and comparison functions"
```

---

### Task 4: Implement frame encoder/decoder

**Files:**
- Create: `src/server/protocol.c` (update)
- Create: `test/frame_test.c`
- Modify: `test/CMakeLists.txt`

**Step 1: Write the failing test**

Create `test/frame_test.c`:

```c
#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/protocol.h"

// frame_encode: 将 data 编码为 magic(2B) + length(4B) + data(N) 格式
// 返回编码后的总帧长度，写入 out_buf（调用者保证 out_buf 至少 FRAME_HEADER_SIZE + data_len 大小）
int frame_encode(const uint8_t* data, uint32_t data_len, uint8_t* out_buf);

// frame_decode: 从 bytebuf 中尝试解码一帧
// 返回 0=需要更多数据, 1=解码成功, -1=帧格式错误
// 成功时设置 out_data 和 out_len
int frame_decode(uint8_t* buf, uint32_t buf_len, uint32_t* consumed,
                 uint8_t** out_data, uint32_t* out_len);

TEST(frame, encode) {
    uint8_t payload[] = {0x01, 0x02, 0x03, 0x04};
    uint8_t out[FRAME_HEADER_SIZE + sizeof(payload)];
    int ret = frame_encode(payload, sizeof(payload), out);

    ASSERT_EQ(ret, FRAME_HEADER_SIZE + (int)sizeof(payload));
    // check magic
    ASSERT_EQ(out[0], 0xCA);
    ASSERT_EQ(out[1], 0xFE);
}

TEST(frame, roundtrip) {
    uint8_t payload[256];
    for (int i = 0; i < 256; i++) payload[i] = (uint8_t)i;

    uint8_t frame[FRAME_HEADER_SIZE + 256];
    int frame_len = frame_encode(payload, 256, frame);

    uint8_t* decoded_data = NULL;
    uint32_t decoded_len = 0;
    uint32_t consumed = 0;
    int ret = frame_decode(frame, frame_len, &consumed, &decoded_data, &decoded_len);

    ASSERT_EQ(ret, 1);
    ASSERT_EQ(consumed, (uint32_t)frame_len);
    ASSERT_EQ(decoded_len, 256);
    ASSERT_EQ(memcmp(payload, decoded_data, 256), 0);
}

TEST(frame, incomplete) {
    uint8_t incomplete[] = {0xCA, 0xFE, 0x00, 0x00, 0x01, 0x00}; // claims length=256 but only 1 byte data
    uint8_t* out_data = NULL;
    uint32_t out_len = 0;
    uint32_t consumed = 0;

    int ret = frame_decode(incomplete, sizeof(incomplete), &consumed, &out_data, &out_len);
    ASSERT_EQ(ret, 0); // need more data
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(frame, encode);
    SUITE_ADD_TEST(frame, roundtrip);
    SUITE_ADD_TEST(frame, incomplete);
    run_default_suite();
    return 0;
}
```

**Step 2: Run test to verify it fails**

```bash
cd build && make frame_test 2>&1 | head -5
```
Expected: Link error — frame_encode/frame_decode not defined.

**Step 3: Implement frame functions in `src/server/protocol.c`**

```c
#include "server/protocol.h"
#include <string.h>
#include <stdlib.h>

int frame_encode(const uint8_t* data, uint32_t data_len, uint8_t* out_buf) {
    frame_header_t* hdr = (frame_header_t*)out_buf;
    hdr->magic = FRAME_MAGIC;
    hdr->length = data_len;
    memcpy(out_buf + FRAME_HEADER_SIZE, data, data_len);
    return FRAME_HEADER_SIZE + data_len;
}

int frame_decode(uint8_t* buf, uint32_t buf_len, uint32_t* consumed,
                 uint8_t** out_data, uint32_t* out_len) {
    *consumed = 0;
    *out_data = NULL;
    *out_len = 0;

    if (buf_len < FRAME_HEADER_SIZE) return 0; // need more data

    frame_header_t* hdr = (frame_header_t*)buf;
    if (hdr->magic != FRAME_MAGIC) return -1; // invalid frame

    uint32_t total = FRAME_HEADER_SIZE + hdr->length;
    if (buf_len < total) return 0; // incomplete frame

    *consumed = total;
    *out_data = buf + FRAME_HEADER_SIZE;
    *out_len = hdr->length;
    return 1;
}
```

Also add function declarations to `src/server/protocol.h`:

```c
// ========== 帧编解码 ==========
int frame_encode(const uint8_t* data, uint32_t data_len, uint8_t* out_buf);
int frame_decode(uint8_t* buf, uint32_t buf_len, uint32_t* consumed,
                 uint8_t** out_data, uint32_t* out_len);
```

**Step 4: Update `test/CMakeLists.txt` — add frame_test**

```cmake
add_executable(frame_test frame_test.c)
target_link_libraries(frame_test ez_cutil_static)
target_include_directories(frame_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(frame_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(frame_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")
```

**Step 5: Run test to verify it passes**

```bash
cd build && make frame_test && bin/frame_test
```
Expected: All tests pass.

**Step 6: Commit**

```bash
git add src/server/protocol.h src/server/protocol.c test/frame_test.c test/CMakeLists.txt
git commit -m "feat: implement frame encoder/decoder"
```

---

## Phase 3: Storage Layer

### Task 5: Implement WAL (Write-Ahead Log)

**Files:**
- Create: `src/storage/wal.h`
- Create: `src/storage/wal.c`
- Create: `test/wal_test.c`
- Modify: `src/storage/CMakeLists.txt`
- Modify: `test/CMakeLists.txt`

**Step 1: Write the failing test**

Create `test/wal_test.c`:

```c
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/wal.h"

TEST(wal, append_and_replay) {
    const char* path = "/tmp/test_wal.log";
    wal_t* wal = wal_open(path);
    ASSERT_EQ(wal != NULL, 1);

    // write 3 entries
    wal_entry_t e1 = {1000, 1, 1024};
    wal_entry_t e2 = {1000, 2, 2048};
    wal_entry_t e3 = {2000, 1, 4096};
    ASSERT_EQ(wal_append(wal, &e1), 0);
    ASSERT_EQ(wal_append(wal, &e2), 0);
    ASSERT_EQ(wal_append(wal, &e3), 0);
    wal_close(wal);

    // replay
    wal_t* wal2 = wal_open(path);
    wal_entry_t entries[4];
    int count = wal_replay(wal2, entries, 4);
    ASSERT_EQ(count, 3);
    ASSERT_EQ(entries[0].offset, 1024);
    ASSERT_EQ(entries[1].offset, 2048);
    ASSERT_EQ(entries[2].offset, 4096);
    wal_close(wal2);

    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(wal, append_and_replay);
    run_default_suite();
    return 0;
}
```

**Step 2: Run test to verify it fails**

```bash
cd build && make wal_test 2>&1 | head -5
```
Expected: Compilation error.

**Step 3: Implement `src/storage/wal.h`**

```c
#ifndef MQ_WAL_H
#define MQ_WAL_H

#include <stdint.h>
#include "server/protocol.h"

// WAL entry: 记录一条索引变更
typedef struct wal_entry_s {
    int64_t timestamp;   // msg_id timestamp
    int64_t sequence;    // msg_id sequence
    int64_t offset;      // 文件偏移
} wal_entry_t;

typedef struct wal_s wal_t;

// 打开/创建 WAL 文件
wal_t* wal_open(const char* path);

// 追加一条记录（fsync 保证持久化）
int wal_append(wal_t* wal, const wal_entry_t* entry);

// 从 WAL 中重放所有记录到 entries 数组，返回实际条目数
int wal_replay(wal_t* wal, wal_entry_t* entries, int max_entries);

// 截断 WAL（索引落盘后调用）
int wal_truncate(wal_t* wal);

// 关闭 WAL
void wal_close(wal_t* wal);

#endif // MQ_WAL_H
```

**Step 4: Implement `src/storage/wal.c`**

```c
#include "storage/wal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// WAL 文件格式：每条记录固定 24 字节 (timestamp:8 + sequence:8 + offset:8)
#define WAL_ENTRY_SIZE (sizeof(int64_t) * 3)

struct wal_s {
    FILE* fp;
    char path[512];
};

wal_t* wal_open(const char* path) {
    wal_t* wal = calloc(1, sizeof(wal_t));
    if (!wal) return NULL;
    strncpy(wal->path, path, sizeof(wal->path) - 1);
    wal->fp = fopen(path, "a+b");
    if (!wal->fp) {
        free(wal);
        return NULL;
    }
    return wal;
}

int wal_append(wal_t* wal, const wal_entry_t* entry) {
    if (!wal || !wal->fp) return -1;
    size_t n = fwrite(entry, WAL_ENTRY_SIZE, 1, wal->fp);
    if (n != 1) return -1;
    fflush(wal->fp);
    fsync(fileno(wal->fp));
    return 0;
}

int wal_replay(wal_t* wal, wal_entry_t* entries, int max_entries) {
    if (!wal || !wal->fp) return -1;

    fseek(wal->fp, 0, SEEK_SET);
    int count = 0;
    wal_entry_t entry;
    while (count < max_entries) {
        size_t n = fread(&entry, WAL_ENTRY_SIZE, 1, wal->fp);
        if (n != 1) break;
        entries[count++] = entry;
    }
    return count;
}

int wal_truncate(wal_t* wal) {
    if (!wal || !wal->fp) return -1;
    // close and reopen with truncation
    fclose(wal->fp);
    wal->fp = fopen(wal->path, "wb");
    if (!wal->fp) return -1;
    return 0;
}

void wal_close(wal_t* wal) {
    if (!wal) return;
    if (wal->fp) fclose(wal->fp);
    free(wal);
}
```

**Step 5: Create `src/storage/CMakeLists.txt`**

```cmake
add_library(mq_storage STATIC storage.c index.c wal.c)
target_include_directories(mq_storage PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(mq_storage ez_cutil_static)
set_target_properties(mq_storage PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_storage PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
```

Create empty stub files `src/storage/storage.c` and `src/storage/index.c` with at least one line each.

**Step 6: Update `test/CMakeLists.txt` — add wal_test**

```cmake
add_executable(wal_test wal_test.c)
target_link_libraries(wal_test mq_storage ez_cutil_static)
target_include_directories(wal_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(wal_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(wal_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")
```

**Step 7: Run test to verify it passes**

```bash
cd build && make wal_test && bin/wal_test
```
Expected: All tests pass.

**Step 8: Commit**

```bash
git add src/storage/ test/wal_test.c test/CMakeLists.txt
git commit -m "feat: implement WAL (write-ahead log) module"
```

---

### Task 6: Implement Storage (append-only data file)

**Files:**
- Update: `src/storage/storage.h`
- Update: `src/storage/storage.c`
- Create: `test/storage_test.c`
- Modify: `test/CMakeLists.txt`

**Step 1: Write the failing test**

Create `test/storage_test.c`:

```c
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/storage.h"

TEST(storage, append_and_read) {
    const char* path = "/tmp/test_storage.data";
    storage_t* store = storage_open(path);
    ASSERT_EQ(store != NULL, 1);

    msg_id_t id1, id2;
    msg_id_assign(&id1, 1000, 1);
    msg_id_assign(&id2, 1000, 2);

    uint8_t data1[] = "hello";
    uint8_t data2[] = "world";

    int64_t offset1 = 0, offset2 = 0;
    ASSERT_EQ(storage_append(store, data1, sizeof(data1), &id1, &offset1), 0);
    ASSERT_EQ(storage_append(store, data2, sizeof(data2), &id2, &offset2), 0);
    ASSERT_EQ(offset1, 0);
    ASSERT_EQ(offset2 > offset1, 1);

    // read by offset
    uint8_t buf[64];
    int64_t len = sizeof(buf);
    ASSERT_EQ(storage_read(store, offset1, buf, &len), 0);
    ASSERT_EQ(len, (int64_t)sizeof(data1));
    ASSERT_EQ(memcmp(buf, data1, sizeof(data1)), 0);

    storage_close(store);
    unlink(path);
}

TEST(storage, reopen_and_append) {
    const char* path = "/tmp/test_storage2.data";
    storage_t* s1 = storage_open(path);
    msg_id_t id = {1000, 1};
    int64_t off = 0;
    uint8_t d[] = "test";
    storage_append(s1, d, sizeof(d), &id, &off);
    storage_close(s1);

    // reopen and append more
    storage_t* s2 = storage_open(path);
    int64_t off2 = 0;
    uint8_t d2[] = "more";
    storage_append(s2, d2, sizeof(d2), &id, &off2);
    ASSERT_EQ(off2 > 0, 1);
    storage_close(s2);

    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(storage, append_and_read);
    SUITE_ADD_TEST(storage, reopen_and_append);
    run_default_suite();
    return 0;
}
```

**Step 2: Run test to verify it fails**

**Step 3: Implement `src/storage/storage.h`**

```c
#ifndef MQ_STORAGE_H
#define MQ_STORAGE_H

#include <stdint.h>
#include <stddef.h>
#include "server/protocol.h"

typedef struct storage_s storage_t;

// 打开/创建数据文件
storage_t* storage_open(const char* path);

// 追加写入数据，分配 msg_id，返回文件偏移
int storage_append(storage_t* store, const uint8_t* data, size_t len,
                   msg_id_t* id, int64_t* offset);

// 按偏移读取数据
int storage_read(storage_t* store, int64_t offset, uint8_t* buf, int64_t* len);

// 获取当前文件末尾偏移（用于 reopen 后续写）
int64_t storage_tail_offset(storage_t* store);

// 关闭
void storage_close(storage_t* store);

#endif // MQ_STORAGE_H
```

**Step 4: Implement `src/storage/storage.c`**

```c
#include "storage/storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ez_util.h"

struct storage_s {
    FILE* fp;
    char path[512];
    int64_t offset;        // 当前写入偏移
    int64_t last_ts;       // 上一次写入的时间戳
    int64_t last_seq;      // 上一次写入的序列号
};

storage_t* storage_open(const char* path) {
    storage_t* store = calloc(1, sizeof(storage_t));
    if (!store) return NULL;
    strncpy(store->path, path, sizeof(store->path) - 1);
    store->fp = fopen(path, "a+b");
    if (!store->fp) {
        free(store);
        return NULL;
    }
    // seek to end to get current offset
    fseek(store->fp, 0, SEEK_END);
    store->offset = (int64_t)ftell(store->fp);
    return store;
}

int storage_append(storage_t* store, const uint8_t* data, size_t len,
                   msg_id_t* id, int64_t* offset) {
    if (!store || !store->fp) return -1;

    // assign msg_id
    int64_t now = mstime();
    if (now == store->last_ts) {
        store->last_seq++;
    } else {
        store->last_ts = now;
        store->last_seq = 1;
    }
    id->timestamp = now;
    id->sequence = store->last_seq;

    // write: [msg_id(16B)] [data_len(4B)] [data(NB)]
    uint8_t hdr[20];
    memcpy(hdr, id, sizeof(msg_id_t));
    uint32_t data_len = (uint32_t)len;
    memcpy(hdr + 16, &data_len, sizeof(uint32_t));

    size_t n1 = fwrite(hdr, sizeof(hdr), 1, store->fp);
    size_t n2 = (len > 0) ? fwrite(data, len, 1, store->fp) : 1;
    if (n1 != 1 || n2 != 1) return -1;
    fflush(store->fp);

    *offset = store->offset;
    store->offset += sizeof(hdr) + len;
    return 0;
}

int storage_read(storage_t* store, int64_t offset, uint8_t* buf, int64_t* len) {
    if (!store || !store->fp) return -1;
    fseek(store->fp, offset, SEEK_SET);
    // read header
    uint8_t hdr[20];
    if (fread(hdr, sizeof(hdr), 1, store->fp) != 1) return -1;
    uint32_t data_len;
    memcpy(&data_len, hdr + 16, sizeof(uint32_t));
    if (data_len > (uint32_t)*len) return -1;
    if (fread(buf, data_len, 1, store->fp) != 1) return -1;
    *len = data_len;
    return 0;
}

int64_t storage_tail_offset(storage_t* store) {
    if (!store) return -1;
    return store->offset;
}

void storage_close(storage_t* store) {
    if (!store) return;
    if (store->fp) fclose(store->fp);
    free(store);
}
```

**Step 5: Update test CMakeLists.txt, run test, commit**

Follow same pattern as Task 5.

---

### Task 7: Implement Index (in-memory hash + mmap persist)

**Files:**
- Update: `src/storage/index.h`
- Update: `src/storage/index.c`
- Create: `test/index_test.c`
- Modify: `test/CMakeLists.txt`

**Step 1: Write the failing test**

```c
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "ez_test.h"
#include "storage/index.h"
#include "server/protocol.h"

TEST(index, add_and_lookup) {
    const char* path = "/tmp/test_index.dat";
    index_t* idx = index_open(path);
    ASSERT_EQ(idx != NULL, 1);

    msg_id_t id1 = {1000, 1};
    msg_id_t id2 = {1000, 2};
    msg_id_t id3 = {2000, 1};

    ASSERT_EQ(index_add(idx, "AAPL", &id1, 1024), 0);
    ASSERT_EQ(index_add(idx, "AAPL", &id2, 2048), 0);
    ASSERT_EQ(index_add(idx, "TSLA", &id3, 4096), 0);

    // lookup
    int64_t offset = 0;
    ASSERT_EQ(index_lookup(idx, "AAPL", &id1, &offset), 0);
    ASSERT_EQ(offset, 1024);

    ASSERT_EQ(index_lookup(idx, "TSLA", &id3, &offset), 0);
    ASSERT_EQ(offset, 4096);

    // not found
    msg_id_t not_exist = {3000, 0};
    ASSERT_EQ(index_lookup(idx, "AAPL", &not_exist, &offset), -1);

    index_close(idx);
    unlink(path);
}

TEST(index, persist_and_reload) {
    const char* path = "/tmp/test_index2.dat";
    index_t* idx1 = index_open(path);
    msg_id_t id = {1000, 1};
    index_add(idx1, "GOOG", &id, 1234);
    index_flush(idx1);  // 持久化到磁盘
    index_close(idx1);

    // reopen
    index_t* idx2 = index_open(path);
    int64_t offset = 0;
    ASSERT_EQ(index_lookup(idx2, "GOOG", &id, &offset), 0);
    ASSERT_EQ(offset, 1234);
    index_close(idx2);

    unlink(path);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    init_default_suite();
    SUITE_ADD_TEST(index, add_and_lookup);
    SUITE_ADD_TEST(index, persist_and_reload);
    run_default_suite();
    return 0;
}
```

**Step 2: Run test to verify it fails**

**Step 3: Implement `src/storage/index.h`**

```c
#ifndef MQ_INDEX_H
#define MQ_INDEX_H

#include <stdint.h>
#include "server/protocol.h"

typedef struct index_s index_t;

index_t* index_open(const char* path);

// 添加索引: symbol + msg_id → offset
int index_add(index_t* idx, const char* symbol, const msg_id_t* id, int64_t offset);

// 查找: symbol + msg_id → offset (返回 0 成功, -1 未找到)
int index_lookup(index_t* idx, const char* symbol, const msg_id_t* id, int64_t* offset);

// 持久化索引到磁盘
int index_flush(index_t* idx);

// 从 WAL 恢复索引
int index_recover_from_wal(index_t* idx, const char* wal_path);

// 关闭
void index_close(index_t* idx);

#endif // MQ_INDEX_H
```

**Step 4: Implement `src/storage/index.c`**

Use `ez_hash.h` for the in-memory hash map. Key is `symbol + msg_id` (struct), value is offset.

```c
#include "storage/index.h"
#include "storage/wal.h"
#include "ez_hash.h"
#include "ez_malloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Index key: symbol(固定16B) + msg_id(16B) = 32B
#define INDEX_SYM_LEN 16

typedef struct index_key_s {
    char symbol[INDEX_SYM_LEN];
    msg_id_t id;
} index_key_t;

// Index value
typedef struct index_val_s {
    int64_t offset;
} index_val_t;

struct index_s {
    hash_t* hash;
    char path[512];
};

static uint32_t index_key_hash(const void* key) {
    return MurmurHash3_x86_32(key, sizeof(index_key_t), 0x12345678);
}

static int index_key_cmp(const void* a, const void* b) {
    return memcmp(a, b, sizeof(index_key_t));
}

index_t* index_open(const char* path) {
    index_t* idx = calloc(1, sizeof(index_t));
    if (!idx) return NULL;
    strncpy(idx->path, path, sizeof(idx->path) - 1);
    idx->hash = hash_create(index_key_cmp, index_key_hash, 1024);
    if (!idx->hash) {
        free(idx);
        return NULL;
    }

    // TODO: 如果索引文件存在，从文件中加载

    return idx;
}

int index_add(index_t* idx, const char* symbol, const msg_id_t* id, int64_t offset) {
    if (!idx) return -1;

    index_key_t* key = ez_malloc(sizeof(index_key_t));
    memset(key->symbol, 0, INDEX_SYM_LEN);
    strncpy(key->symbol, symbol, INDEX_SYM_LEN - 1);
    key->id = *id;

    index_val_t* val = ez_malloc(sizeof(index_val_t));
    val->offset = offset;

    // remove old if exists
    hash_del(idx->hash, key);
    hash_put(idx->hash, key, val);
    return 0;
}

int index_lookup(index_t* idx, const char* symbol, const msg_id_t* id, int64_t* offset) {
    if (!idx) return -1;

    index_key_t key;
    memset(key.symbol, 0, INDEX_SYM_LEN);
    strncpy(key.symbol, symbol, INDEX_SYM_LEN - 1);
    key.id = *id;

    index_val_t* val = hash_get(idx->hash, &key);
    if (!val) return -1;
    *offset = val->offset;
    return 0;
}

int index_flush(index_t* idx) {
    if (!idx) return -1;
    // TODO: serialize hash to index file
    // For now, use a simple format: iterate and write to file
    // Will be implemented with mmap in full version
    return 0;
}

int index_recover_from_wal(index_t* idx, const char* wal_path) {
    if (!idx) return -1;
    wal_t* wal = wal_open(wal_path);
    if (!wal) return -1;

    wal_entry_t entries[4096];
    int count = wal_replay(wal, entries, 4096);
    // WAL entries contain (timestamp, sequence, offset)
    // But we also need the symbol. For now, this is a placeholder.
    // Full implementation: WAL entries need to include symbol.

    wal_close(wal);
    return 0;
}

void index_close(index_t* idx) {
    if (!idx) return;
    // TODO: free all keys and values in hash
    hash_destroy(idx->hash);
    free(idx);
}
```

**Step 5: Run test, commit**

Follow same pattern.

---

### Task 8: Enhance WAL to include symbol field

**Files:**
- Update: `src/storage/wal.h`
- Update: `src/storage/wal.c`
- Update: `test/wal_test.c`

The current WAL only stores (timestamp, sequence, offset). We need the symbol to recover the full index. Add symbol field:

```c
typedef struct wal_entry_s {
    int64_t timestamp;
    int64_t sequence;
    int64_t offset;
    char symbol[16];  // 标的名称，固定16字节
} wal_entry_t;
```

Update all WAL code accordingly, update tests.

---

## Phase 4: Pipeline (XZ + Protobuf)

### Task 9: Implement XZ compress/decompress

**Files:**
- Create: `src/server/pipeline.h`
- Create: `src/server/pipeline.c`
- Create: `test/xz_test.c`
- Modify: `test/CMakeLists.txt`

**Step 1: Write failing test for XZ roundtrip**

```c
#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/pipeline.h"

TEST(xz, roundtrip) {
    uint8_t input[] = "This is a test message for XZ compression. "
                       "Protobuf serialized data will be compressed.";
    size_t input_len = sizeof(input) - 1;

    uint8_t compressed[4096];
    size_t comp_len = sizeof(compressed);
    ASSERT_EQ(xz_compress(input, input_len, compressed, &comp_len), 0);
    ASSERT_EQ(comp_len > 0, 1);

    uint8_t decompressed[4096];
    size_t decomp_len = sizeof(decompressed);
    ASSERT_EQ(xz_decompress(compressed, comp_len, decompressed, &decomp_len), 0);
    ASSERT_EQ(decomp_len, input_len);
    ASSERT_EQ(memcmp(input, decompressed, input_len), 0);
}

int main(int argc, char** argv) {
    init_default_suite();
    SUITE_ADD_TEST(xz, roundtrip);
    run_default_suite();
}
```

**Step 2: Implement `src/server/pipeline.h`**

```c
#ifndef MQ_PIPELINE_H
#define MQ_PIPELINE_H

#include <stdint.h>
#include <stddef.h>

// XZ 压缩 (level 1 速度优先)
int xz_compress(const uint8_t* input, size_t input_len,
                uint8_t* output, size_t* output_len);

// XZ 解压
int xz_decompress(const uint8_t* input, size_t input_len,
                  uint8_t* output, size_t* output_len);

// Protobuf Packet 封装: type + body → 序列化
int packet_encode(int type, const uint8_t* body, size_t body_len,
                  uint8_t* out, size_t* out_len);

// Protobuf Packet 解封装: data → type + body
int packet_decode(const uint8_t* data, size_t data_len,
                  int* type, const uint8_t** body, size_t* body_len);

// 完整 Pipeline 编码: protobuf → xz → frame
int pipeline_encode(int pkt_type, const uint8_t* body, size_t body_len,
                    uint8_t* out, size_t* out_len);

// 完整 Pipeline 解码: frame → xz → protobuf
int pipeline_decode(const uint8_t* frame, size_t frame_len,
                    int* pkt_type, uint8_t* body, size_t* body_len);

#endif // MQ_PIPELINE_H
```

**Step 3: Implement XZ functions in `src/server/pipeline.c`**

```c
#include "server/pipeline.h"
#include <lzma.h>
#include <stdlib.h>
#include <string.h>
#include "messages.pb-c.h"

int xz_compress(const uint8_t* input, size_t input_len,
                uint8_t* output, size_t* output_len) {
    lzma_options_lzma opt;
    lzma_lzma_preset(&opt, 1); // level 1

    lzma_stream strm = LZMA_STREAM_INIT;
    lzma_ret ret = lzma_alone_encoder(&strm, &opt);
    if (ret != LZMA_OK) return -1;

    strm.next_in = input;
    strm.avail_in = input_len;
    strm.next_out = output;
    strm.avail_out = *output_len;

    ret = lzma_code(&strm, LZMA_FINISH);
    lzma_end(&strm);

    if (ret != LZMA_STREAM_END) return -1;
    *output_len = strm.total_out;
    return 0;
}

int xz_decompress(const uint8_t* input, size_t input_len,
                  uint8_t* output, size_t* output_len) {
    lzma_stream strm = LZMA_STREAM_INIT;
    lzma_ret ret = lzma_alone_decoder(&strm, UINT64_MAX);
    if (ret != LZMA_OK) return -1;

    strm.next_in = input;
    strm.avail_in = input_len;
    strm.next_out = output;
    strm.avail_out = *output_len;

    ret = lzma_code(&strm, LZMA_FINISH);
    lzma_end(&strm);

    if (ret != LZMA_STREAM_END && ret != LZMA_OK) return -1;
    *output_len = strm.total_out;
    return 0;
}

// packet_encode/decode/pipeline_encode/pipeline_decode
// implement using protobuf-c MqttPacket serialization
```

**Step 4: Add `-llzma` to `src/server/CMakeLists.txt`**

```cmake
add_library(mq_server STATIC server.c session.c state_machine.c pipeline.c protocol.c)
target_include_directories(mq_server PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(mq_server ez_cutil_static mq_proto lzma)
set_target_properties(mq_server PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_server PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
```

**Step 5: Run test, commit**

---

### Task 10: Implement Protobuf packet encode/decode and full pipeline

**Files:**
- Update: `src/server/pipeline.c`
- Create: `test/pipeline_test.c`
- Modify: `test/CMakeLists.txt`

**Step 1: Write failing test for full pipeline roundtrip**

```c
#include <stdio.h>
#include <string.h>
#include "ez_test.h"
#include "server/pipeline.h"
#include "messages.pb-c.h"

TEST(pipeline, encode_decode_roundtrip) {
    // Create a heartbeat packet
    Mqtt__Heartbeat hb = MQTT__HEARTBEAT__INIT;
    hb.timestamp = 1234567890;
    size_t body_len = mqtt__heartbeat__get_packed_size(&hb);

    uint8_t* body = malloc(body_len);
    mqtt__heartbeat__pack(&hb, body);

    // Full pipeline encode
    uint8_t frame[4096];
    size_t frame_len = sizeof(frame);
    ASSERT_EQ(pipeline_encode(PKT_HEARTBEAT, body, body_len, frame, &frame_len), 0);

    // Full pipeline decode
    int pkt_type = 0;
    uint8_t decoded_body[4096];
    size_t decoded_len = sizeof(decoded_body);
    ASSERT_EQ(pipeline_decode(frame, frame_len, &pkt_type, decoded_body, &decoded_len), 0);
    ASSERT_EQ(pkt_type, PKT_HEARTBEAT);

    // Verify decoded heartbeat
    Mqtt__Heartbeat* hb2 = mqtt__heartbeat__unpack(NULL, decoded_len, decoded_body);
    ASSERT_EQ(hb2 != NULL, 1);
    ASSERT_EQ(hb2->timestamp, 1234567890);
    mqtt__heartbeat__free_unpacked(hb2, NULL);

    free(body);
}

int main(int argc, char** argv) {
    init_default_suite();
    SUITE_ADD_TEST(pipeline, encode_decode_roundtrip);
    run_default_suite();
}
```

**Step 2: Implement remaining pipeline functions**

In `src/server/pipeline.c`, implement `packet_encode`, `packet_decode`, `pipeline_encode`, `pipeline_decode`:

```c
int packet_encode(int type, const uint8_t* body, size_t body_len,
                  uint8_t* out, size_t* out_len) {
    Mqtt__Packet pkt = MQTT__PACKET__INIT;
    pkt.type = type;
    pkt.body.data = (uint8_t*)body;
    pkt.body.len = body_len;

    size_t size = mqtt__packet__get_packed_size(&pkt);
    if (size > *out_len) return -1;
    mqtt__packet__pack(&pkt, out);
    *out_len = size;
    return 0;
}

int packet_decode(const uint8_t* data, size_t data_len,
                  int* type, const uint8_t** body, size_t* body_len) {
    Mqtt__Packet* pkt = mqtt__packet__unpack(NULL, data_len, data);
    if (!pkt) return -1;
    *type = pkt->type;
    *body = pkt->body.data;
    *body_len = pkt->body.len;
    // Note: caller must free pkt via mqtt__packet__free_unpacked
    // For simplicity, we'll manage this differently in session handler
    mqtt__packet__free_unpacked(pkt, NULL);
    return 0;
}
```

**Important note:** The `packet_decode` function unpacks and frees in one call. The session handler will need a different approach — unpack, process, then free. Adjust the design: `packet_decode` should return the unpacked Packet pointer, and the caller is responsible for freeing it.

```c
Mqtt__Packet* packet_decode(const uint8_t* data, size_t data_len);
void packet_free(Mqtt__Packet* pkt);
```

Update header and test accordingly.

**Step 3: Run test, commit**

---

## Phase 5: Session & State Machine

### Task 11: Implement Session Manager

**Files:**
- Create: `src/server/session.h`
- Create: `src/server/session.c`
- Create: `test/session_test.c`
- Modify: `test/CMakeLists.txt`

**Design:**

```c
typedef enum {
    ROLE_NONE = 0,
    ROLE_PRODUCER = 1,
    ROLE_CONSUMER = 2,
} role_t;

typedef struct session_s {
    int fd;
    role_t role;
    char token[64];

    // consumer fields
    msg_id_t last_msg_id;      // last consumed msg_id
    char symbols[64][16];      // subscribed symbols
    int symbol_count;
    int max_symbols;

    struct session_s* next;
} session_t;

session_t* session_create(int fd);
void session_destroy(session_t* s);
void session_set_role(session_t* s, role_t role);
void session_set_token(session_t* s, const char* token);
int session_add_symbol(session_t* s, const char* symbol);
int session_remove_symbol(session_t* s, const char* symbol);
int session_has_symbol(session_t* s, const char* symbol);
```

**Test:** Create/destroy session, set role, add/remove symbols, has_symbol.

---

### Task 12: Implement State Machine

**Files:**
- Create: `src/server/state_machine.h`
- Create: `src/server/state_machine.c`
- Create: `test/state_machine_test.c`
- Modify: `test/CMakeLists.txt`

**Design:**

```c
typedef enum {
    STATE_INIT = 0,
    STATE_AUTH,
    STATE_SUBSCRIBED,
    STATE_CONSUMING,
    STATE_PRODUCER_AUTH,
    STATE_PRODUCING,
    STATE_CLOSED,
} session_state_t;

typedef enum {
    EVT_CONNECT,
    EVT_AUTH_SUCCESS,
    EVT_AUTH_FAIL,
    EVT_SUBSCRIBE,
    EVT_UNSUBSCRIBE_ALL,
    EVT_DISCONNECT,
} state_event_t;

// 状态转换函数，返回新状态
session_state_t sm_transition(session_state_t current, state_event_t event);
const char* sm_state_name(session_state_t state);
```

**Test:** Verify all valid transitions and reject invalid ones.

Valid transitions:
- INIT + AUTH_SUCCESS(role=consumer) → AUTH
- INIT + AUTH_SUCCESS(role=producer) → PRODUCER_AUTH
- INIT + AUTH_FAIL → CLOSED
- AUTH + SUBSCRIBE → SUBSCRIBED
- AUTH + DISCONNECT → CLOSED
- SUBSCRIBED + SUBSCRIBE → SUBSCRIBED (dynamic add)
- SUBSCRIBED + UNSUBSCRIBE_ALL → AUTH
- SUBSCRIBED + DISCONNECT → CLOSED
- CONSUMING + DISCONNECT → CLOSED
- PRODUCER_AUTH + AUTH_SUCCESS → PRODUCING (or auto-transition)

---

## Phase 6: Auth Module

### Task 13: Implement Auth Module

**Files:**
- Create: `src/auth/auth.h`
- Create: `src/auth/auth.c`
- Create: `test/auth_test.c`
- Modify: `src/auth/CMakeLists.txt`
- Modify: `test/CMakeLists.txt`

**Design:**

```c
typedef struct auth_config_s {
    char* username;
    char* password_hash;  // SHA-256 of password
    char* role;           // "producer" | "consumer"
} auth_config_t;

typedef struct auth_s auth_t;

auth_t* auth_create();
int auth_load_users(auth_t* a, const char* config_path);
int auth_verify(auth_t* a, const char* username, const char* password, const char* role);
int auth_generate_token(auth_t* a, char* token_out, size_t token_len);
int auth_validate_token(auth_t* a, const char* token);
void auth_destroy(auth_t* a);
```

User config file format (JSON or simple text):
```
user1:password_hash1:consumer
user2:password_hash2:producer
```

**Test:** Load users, verify correct credentials, reject wrong ones, generate/validate token.

---

## Phase 7: Message Queue

### Task 14: Implement Message Queue with time-window batching

**Files:**
- Create: `src/mq/mq.h`
- Create: `src/mq/mq.c`
- Create: `test/mq_test.c`
- Modify: `src/mq/CMakeLists.txt`
- Modify: `test/CMakeLists.txt`

**Design:**

```c
typedef struct mq_s mq_t;

mq_t* mq_create(int window_ms);  // window_ms: 时间窗口大小（毫秒）

// 生产者写入消息
int mq_publish(mq_t* mq, const msg_id_t* id, const char** symbols, int sym_count,
               const uint8_t* data, size_t data_len);

// 消费者注册
int mq_subscribe(mq_t* mq, session_t* session, const msg_id_t* last_id,
                 const char** symbols, int sym_count);

// 取消订阅
int mq_unsubscribe(mq_t* mq, session_t* session, const char** symbols, int sym_count);

// 获取下一个批量推送的消息（已按 msg_id 排序）
// 返回消息数组的指针和数量
int mq_poll(mq_t* mq, session_t* session,
            const uint8_t** out_data, size_t* out_len,
            msg_id_t* last_pushed_id);

void mq_destroy(mq_t* mq);
```

**Core logic:**
- Maintain a global message buffer (ring buffer or linked list)
- Each message has: msg_id, symbol list, payload
- When `mq_poll` is called, collect messages where:
  - msg_id > session's last_msg_id
  - symbol matches session's subscribed list
- Apply 10ms time window: only collect messages within the window
- Sort by msg_id globally
- Return batch

**Test:** Publish messages, subscribe, verify poll returns correct ordered batch.

---

## Phase 8: Network Layer (TLS + Multi-thread Reactor)

### Task 15: Implement TLS wrapper

**Files:**
- Create: `src/server/tls.h`
- Create: `src/server/tls.c`

**Design:**

```c
typedef struct tls_ctx_s tls_ctx_t;
typedef struct tls_session_s tls_session_t;

tls_ctx_t* tls_ctx_create(const char* cert_file, const char* key_file);
void tls_ctx_destroy(tls_ctx_t* ctx);

// TLS accept (server side)
tls_session_t* tls_accept(tls_ctx_t* ctx, int fd);
// TLS read/write (replaces ez_net_read/ez_net_write for TLS connections)
int tls_read(tls_session_t* tls, uint8_t* buf, size_t len, ssize_t* nread);
int tls_write(tls_session_t* tls, const uint8_t* buf, size_t len, ssize_t* nwritten);
void tls_close(tls_session_t* tls);
```

---

### Task 16: Implement multi-thread Reactor server

**Files:**
- Create: `src/server/server.h`
- Create: `src/server/server.c`
- Update: `src/server/CMakeLists.txt` (add `-lssl -lcrypto`)

**Design:**

```c
typedef struct server_config_s {
    char* bind_addr;
    int port;
    int worker_count;       // worker 线程数
    char* cert_file;        // TLS 证书
    char* key_file;         // TLS 私钥
    char* auth_config;      // 用户配置文件
    char* data_dir;         // 数据目录
    char* wal_path;         // WAL 路径
    char* index_path;       // 索引文件路径
    int batch_window_ms;    // 批量推送窗口
} server_config_t;

typedef struct server_s server_t;

server_t* server_create(server_config_t* config);
int server_start(server_t* svr);
void server_stop(server_t* svr);
void server_destroy(server_t* svr);
```

**Architecture:**
1. Main thread: `ez_net_tcp_server()` + `ez_create_file_event()` for accept
2. On accept: round-robin assign fd to worker thread's event loop
3. Worker thread: process Protocol frame → Pipeline decode → State Machine → dispatch
4. Use `pthread_create` for workers, each with own `ez_event_loop_t`

---

### Task 17: Wire everything together — integration

Connect all modules in the server's event loop:
- Worker readable callback: read data → frame decode → pipeline decode → state machine dispatch
- AUTH_REQ → auth verify → set session state
- SUB_REQ → register with MQ → set session state
- DATA_WRITE → storage append + index add + WAL + MQ publish
- Heartbeat timer per session

---

## Phase 9: Backup Module

### Task 18: Implement MinIO backup module

**Files:**
- Create: `src/backup/backup.h`
- Create: `src/backup/backup.c`
- Create: `src/backup/CMakeLists.txt`

**Design:**

```c
typedef struct backup_config_s {
    char* minio_endpoint;     // e.g. "localhost:9000"
    char* minio_access_key;
    char* minio_secret_key;
    char* minio_bucket;       // e.g. "mq-backup"
    char* data_dir;           // local data directory
} backup_config_t;

typedef struct backup_s backup_t;

backup_t* backup_create(backup_config_t* config);
int backup_trigger(backup_t* b, int days_before);  // upload files older than N days
int backup_status(backup_t* b);
void backup_destroy(backup_t* b);
```

**Implementation:** Use MinIO C SDK (libminio) or HTTP client with S3-compatible API. List local data files, filter by mtime, upload via PUT to MinIO.

---

## Phase 10: HA Module

### Task 19: Implement HA heartbeat module

**Files:**
- Create: `src/server/ha.h`
- Create: `src/server/ha.c`

**Design:**

```c
typedef struct ha_config_s {
    char* peer_addr;      // 对端地址
    int peer_port;
    int ping_interval_ms; // 3000
    int timeout_ms;       // 10000
} ha_config_t;

typedef struct ha_s ha_t;

ha_t* ha_create(ha_config_t* config);
int ha_start(ha_t* ha);
int ha_is_active(ha_t* ha);  // 1=本节点活跃, 0=对端活跃
void ha_stop(ha_t* ha);
void ha_destroy(ha_t* ha);
```

**Implementation:** Timer event in event loop, send ping to peer every 3s, if no pong within 10s, mark peer as down. Use `ez_create_time_event()`.

---

## Phase 11: Final Integration & Testing

### Task 20: End-to-end integration test

**Files:**
- Create: `test/e2e_test.c`

**Test scenario:**
1. Start server
2. Producer connects → AUTH (producer) → DATA_WRITE (trade data)
3. Consumer connects → AUTH (consumer) → SUB_REQ
4. Verify consumer receives DATA_PUSH
5. Consumer disconnects → reconnects with last_msg_id → verify resume from correct position
6. Consumer sends UNSUB_REQ → verify stops receiving

---

## Task Dependency Graph

```
Task 1 (skeleton) → Task 2 (deps)
Task 2 → Task 3 (msg_id) → Task 4 (frame)
Task 4 → Task 5 (WAL) → Task 6 (storage) → Task 7 (index) → Task 8 (WAL enhance)
Task 8 → Task 9 (XZ) → Task 10 (pipeline)
Task 10 → Task 11 (session) → Task 12 (state machine)
Task 12 → Task 13 (auth)
Task 10 + Task 13 → Task 14 (MQ)
Task 14 → Task 15 (TLS) → Task 16 (reactor) → Task 17 (integration)
Task 17 → Task 18 (backup)
Task 17 → Task 19 (HA)
Task 19 → Task 20 (e2e test)
```

**Parallelizable:**
- Task 5/6/7 can be developed in sequence but tests are independent
- Task 13 (auth) can start after Task 12
- Task 15 (TLS) and Task 14 (MQ) can be developed in parallel
- Task 18 (backup) and Task 19 (HA) can be developed in parallel
