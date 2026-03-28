#ifndef MQ_WAL_H
#define MQ_WAL_H

#include <stdint.h>
#include "server/protocol.h"

// WAL entry: 记录一条索引变更
typedef struct wal_entry_s {
    int64_t timestamp;   // msg_id timestamp
    int64_t sequence;    // msg_id sequence
    int64_t offset;      // 文件偏移
    char symbol[16];     // 标的名称，固定16字节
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
