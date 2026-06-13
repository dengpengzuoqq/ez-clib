# auth 模块 - 认证授权
add_library(mq_auth STATIC auth.c)
target_include_directories(mq_auth PUBLIC ${CMAKE_SOURCE_DIR}/../c_core/src)
target_link_libraries(mq_auth ez_cutil_static ssl crypto)
set_target_properties(mq_auth PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_auth PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
