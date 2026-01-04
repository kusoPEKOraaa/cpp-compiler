cmake_minimum_required(VERSION 3.16)
#考试改3.15

project(Compiler)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 设置输出可执行文件名为 Compiler
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# 包含头文件目录
include_directories(include)

# 添加源文件
file(GLOB_RECURSE SOURCES "src/*.cpp")

# 创建可执行文件
add_executable(Compiler ${SOURCES})

#测试删这个
# 设置编译选项
target_compile_options(Compiler PRIVATE -Wall -Wextra -std=c++17)
