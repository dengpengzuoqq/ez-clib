# backup 模块 - 备份恢复
add_library(mq_backup STATIC backup.c)
target_include_directories(mq_backup PUBLIC ${CMAKE_SOURCE_DIR}/../c_core/src)
target_link_libraries(mq_backup ez_cutil_static)
set_target_properties(mq_backup PROPERTIES LINKER_LANGUAGE "C")
set_target_properties(mq_backup PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")
