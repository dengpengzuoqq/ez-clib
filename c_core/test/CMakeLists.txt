# c_core 核心库测试构建配置

add_executable(string_test string_test.c)
target_link_libraries(string_test ez_cutil_static)

add_executable(rbtree_test rbtree_test.c)
target_link_libraries(rbtree_test ez_cutil_static)

add_executable(sm4_test sm4_test.c)
target_link_libraries(sm4_test ez_cutil_static)
