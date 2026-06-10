# ez_cutil 核心库配置

set(CMAKE_C_FLAGS "-mavx2")

# 核心源文件列表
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

# 静态库
add_library(ez_cutil_static STATIC ${CORE_SRC_LIST})
set_target_properties(ez_cutil_static PROPERTIES OUTPUT_NAME "ez_c")
set_target_properties(ez_cutil_static PROPERTIES CLEAN_DIRECT_OUTPUT 1)
set_target_properties(ez_cutil_static PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(ez_cutil_static PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")

# 子模块
ADD_SUBDIRECTORY(proto)
ADD_SUBDIRECTORY(storage)
ADD_SUBDIRECTORY(mq)
ADD_SUBDIRECTORY(auth)
ADD_SUBDIRECTORY(server)
ADD_SUBDIRECTORY(backup)
ADD_SUBDIRECTORY(client)
