# c_core 核心工具库构建配置
# 支持独立构建和作为子项目引入两种方式
cmake_minimum_required(VERSION 3.10)

project(ez_cutil VERSION 2.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

set(CMAKE_C_FLAGS "-Wall -Wextra -mavx2")
set(CMAKE_C_FLAGS_DEBUG "-g -O0 -DDEBUG")
set(CMAKE_C_FLAGS_RELEASE "-O3 -DNDEBUG")

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

# 独立构建时设置输出路径
if(_EZ_CUTIL_IS_TOP_LEVEL)
  set(CMAKE_VERBOSE_MAKEFILE ON)
  set(CMAKE_C_COMPILER clang)
  set(CMAKE_CXX_COMPILER clang++)
  set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)
  set(LIBRARY_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/lib)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
  message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
  message(STATUS "C_FLAGS: ${CMAKE_C_FLAGS}")
endif()

add_subdirectory(src)
add_subdirectory(test)
