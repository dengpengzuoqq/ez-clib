# mq 模块 - 消息队列核心
add_library(mq_module STATIC mq.c)
target_include_directories(mq_module PUBLIC ${CMAKE_SOURCE_DIR}/../c_core/src)
target_link_libraries(mq_module ez_cutil_static)
set_target_properties(mq_module PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_module PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
