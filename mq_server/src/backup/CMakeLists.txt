# backup 模块 - 备份恢复
add_library(mq_backup STATIC backup.c)
target_link_libraries(mq_backup ez_cutil_static)
set_target_properties(mq_backup PROPERTIES LINKER_LANGUAGE "C")
