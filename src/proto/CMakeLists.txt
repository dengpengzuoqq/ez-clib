find_program(PROTOC protoc)
find_program(GRPC_C_PLUGIN grpc_c_plugin)

# Generate C code from .proto
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_SOURCE_DIR}/messages.pb-c.c ${CMAKE_CURRENT_SOURCE_DIR}/messages.pb-c.h
    COMMAND ${PROTOC} --c_out=${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/messages.proto
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/messages.proto
    COMMENT "Generating Protobuf C code"
)

add_library(mq_proto STATIC messages.pb-c.c)
target_include_directories(mq_proto PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mq_proto protobuf-c)
set_target_properties(mq_proto PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_proto PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")

# msg_id test
add_executable(msg_id_test msg_id_test.c)
target_include_directories(msg_id_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(msg_id_test ez_cutil_static)
enable_testing()
add_test(NAME msg_id_test COMMAND msg_id_test)
