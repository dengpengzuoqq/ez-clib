# proto 模块 - Protobuf 消息定义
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
