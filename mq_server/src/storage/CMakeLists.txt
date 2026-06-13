# storage 模块 - 存储引擎（WAL、索引）
add_library(mq_storage STATIC storage.c index.c wal.c)
target_include_directories(mq_storage PUBLIC ${CMAKE_SOURCE_DIR}/../c_core/src)
target_link_libraries(mq_storage ez_cutil_static)
set_target_properties(mq_storage PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_storage PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
