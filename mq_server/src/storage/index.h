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
