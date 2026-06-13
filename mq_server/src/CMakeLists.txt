# MQ Server 源码子模块配置

# 全局包含目录：mq_server/src（跨模块引用如 "server/protocol.h"）
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(proto)
add_subdirectory(storage)
add_subdirectory(mq)
add_subdirectory(auth)
add_subdirectory(server)
add_subdirectory(backup)
add_subdirectory(client)
