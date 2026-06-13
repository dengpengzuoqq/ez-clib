# client 模块 - MQ 客户端
add_library(mq_client STATIC client.c tls_client.c)
target_include_directories(mq_client PUBLIC ${CMAKE_SOURCE_DIR}/../c_core/src)
target_link_libraries(mq_client mq_server ez_cutil_static mq_proto lzma ssl crypto pthread)
