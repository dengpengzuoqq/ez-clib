set(CMAKE_C_FLAGS "-mavx2")

include_directories(
        ${CMAKE_CURRENT_SOURCE_DIR}/../src
)
link_directories(BEFORE /usr/local/lib)

# build exe
add_executable(echo_svr echo_s.c cust_sign.c)
target_link_libraries(echo_svr ez_cutil_static)
set_target_properties(echo_svr PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(echo_svr PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(echo_cli echo_c.c cust_sign.c)
target_link_libraries(echo_cli ez_cutil_static)
set_target_properties(echo_cli PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(echo_cli PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(sm4_test sm4_test.c)
target_link_libraries(sm4_test ez_cutil_static)
set_target_properties(sm4_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(sm4_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(frame_test frame_test.c)
target_link_libraries(frame_test ez_cutil_static mq_server)
target_include_directories(frame_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(frame_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(frame_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(wal_test wal_test.c)
target_link_libraries(wal_test mq_storage ez_cutil_static)
target_include_directories(wal_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(wal_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(wal_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(storage_test storage_test.c)
target_link_libraries(storage_test mq_storage ez_cutil_static)
target_include_directories(storage_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(storage_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(storage_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(index_test index_test.c)
target_link_libraries(index_test mq_storage ez_cutil_static)
target_include_directories(index_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(index_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(index_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(xz_test xz_test.c)
target_link_libraries(xz_test mq_server ez_cutil_static mq_proto lzma)
target_include_directories(xz_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(xz_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(xz_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(pipeline_test pipeline_test.c)
target_link_libraries(pipeline_test mq_server ez_cutil_static mq_proto lzma)
target_include_directories(pipeline_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(pipeline_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(pipeline_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(session_test session_test.c)
target_link_libraries(session_test mq_server ez_cutil_static)
target_include_directories(session_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(session_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(session_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(state_machine_test state_machine_test.c)
target_link_libraries(state_machine_test mq_server ez_cutil_static)
target_include_directories(state_machine_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(state_machine_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(state_machine_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(auth_test auth_test.c)
target_link_libraries(auth_test mq_auth ez_cutil_static ssl crypto)
target_include_directories(auth_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(auth_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(auth_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(mq_test mq_test.c)
target_link_libraries(mq_test mq_module mq_server ez_cutil_static)
target_include_directories(mq_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(mq_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(e2e_test e2e_test.c)
target_link_libraries(e2e_test mq_server mq_module mq_storage mq_auth ez_cutil_static mq_proto lzma ssl crypto)
target_include_directories(e2e_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(e2e_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(e2e_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(msg_id_test msg_id_test.c)
target_link_libraries(msg_id_test ez_cutil_static)
target_include_directories(msg_id_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(msg_id_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(msg_id_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(string_test string_test.c)
target_link_libraries(string_test ez_cutil_static)
target_include_directories(string_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(string_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(string_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")

add_executable(client_test client_test.c)
target_link_libraries(client_test mq_client mq_server mq_module mq_storage mq_auth ez_cutil_static mq_proto lzma ssl crypto pthread)
target_include_directories(client_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(client_test PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(client_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXECUTABLE_OUTPUT_PATH}")
