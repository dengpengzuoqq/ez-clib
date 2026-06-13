# MQ Server 测试构建配置

# 测试需要引用 mq_server/src 下的头文件
include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
)

# echo 服务端
add_executable(echo_svr echo_s.c cust_sign.c)
target_link_libraries(echo_svr ez_cutil_static)

# echo 客户端
add_executable(echo_cli echo_c.c cust_sign.c)
target_link_libraries(echo_cli ez_cutil_static)

# 协议帧测试
add_executable(frame_test frame_test.c)
target_link_libraries(frame_test mq_server ez_cutil_static)

# WAL 测试
add_executable(wal_test wal_test.c)
target_link_libraries(wal_test mq_storage ez_cutil_static)

# 存储测试
add_executable(storage_test storage_test.c)
target_link_libraries(storage_test mq_storage ez_cutil_static)

# 索引测试
add_executable(index_test index_test.c)
target_link_libraries(index_test mq_storage ez_cutil_static)

# xz 压缩测试
add_executable(xz_test xz_test.c)
target_link_libraries(xz_test mq_server ez_cutil_static mq_proto lzma)

# 管道测试
add_executable(pipeline_test pipeline_test.c)
target_link_libraries(pipeline_test mq_server ez_cutil_static mq_proto lzma)

# 会话测试
add_executable(session_test session_test.c)
target_link_libraries(session_test mq_server ez_cutil_static)

# 状态机测试
add_executable(state_machine_test state_machine_test.c)
target_link_libraries(state_machine_test mq_server ez_cutil_static)

# 认证测试
add_executable(auth_test auth_test.c)
target_link_libraries(auth_test mq_auth ez_cutil_static ssl crypto)

# 消息队列测试
add_executable(mq_test mq_test.c)
target_link_libraries(mq_test mq_module mq_server ez_cutil_static)

# 端到端测试
add_executable(e2e_test e2e_test.c)
target_link_libraries(e2e_test mq_server mq_module mq_storage mq_auth ez_cutil_static mq_proto lzma ssl crypto)

# 消息ID测试
add_executable(msg_id_test msg_id_test.c)
target_link_libraries(msg_id_test ez_cutil_static)

# 客户端测试
add_executable(client_test client_test.c)
target_link_libraries(client_test mq_client mq_server mq_module mq_storage mq_auth ez_cutil_static mq_proto lzma ssl crypto pthread)
