# server 模块 - MQ 服务端（会话、管道、状态机、协议、TLS、高可用）
add_library(mq_server STATIC server.c session.c state_machine.c pipeline.c protocol.c tls.c ha.c)
target_include_directories(mq_server PUBLIC ${CMAKE_SOURCE_DIR}/../c_core/src)
target_link_libraries(mq_server ez_cutil_static mq_proto lzma ssl crypto)
set_target_properties(mq_server PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_server PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
