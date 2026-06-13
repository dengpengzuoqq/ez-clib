# c_core 核心库源码构建配置

set(CORE_SRC_LIST
    ez_max_heap.c
    ez_daemon.c
    ez_event.c
    ez_net.c
    ez_hash.c
    ez_log.c
    ez_malloc.c
    ez_util.c
    ez_rbtree.c
    ez_list.c
    ez_rwlock.c
    ez_string.c
    ez_test.c
    ez_bytebuf.c
    ez_sm4.c
)

add_library(ez_cutil_static STATIC ${CORE_SRC_LIST})
set_target_properties(ez_cutil_static PROPERTIES OUTPUT_NAME "ez_c")

# 公开头文件目录，依赖此库的目标自动获得 include 路径
target_include_directories(ez_cutil_static PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
