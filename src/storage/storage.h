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
