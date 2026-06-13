# proto 模块 - Protobuf 消息定义
find_program(PROTOC protoc)
find_program(PROTOC_GEN_C protoc-gen-c)

set(PROTO_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(PROTO_SRC ${CMAKE_CURRENT_SOURCE_DIR}/messages.proto)

add_custom_command(
    OUTPUT ${PROTO_GEN_DIR}/messages.pb-c.c ${PROTO_GEN_DIR}/messages.pb-c.h
    COMMAND ${PROTOC} --plugin=protoc-gen-c=${PROTOC_GEN_C} -I${CMAKE_CURRENT_SOURCE_DIR} --c_out=${PROTO_GEN_DIR} ${PROTO_SRC}
    DEPENDS ${PROTO_SRC}
    COMMENT "Generating Protobuf C code"
)

add_library(mq_proto STATIC ${PROTO_GEN_DIR}/messages.pb-c.c)
target_include_directories(mq_proto PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${PROTO_GEN_DIR})
target_link_libraries(mq_proto protobuf-c)
set_target_properties(mq_proto PROPERTIES LINKER_LANGUAGE "C")
