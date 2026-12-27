# 编译 mod 的 C++ 部分。在这个目录中运行：
#   cmake -B .build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build .build
# 构建目录以 . 开头，cerdr 不会监视它。
cmake_minimum_required(VERSION 3.21)
project(code_view LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 6.7 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.7)

# cerdr 在 mod 的目录中寻找 mod.json 里 plugin 指定的模块，因此输出到 CodeView 目录
set(output ${CMAKE_CURRENT_SOURCE_DIR}/CodeView)
if(NOT PROJECT_IS_TOP_LEVEL)  # 作为 cerdr 的测试编译时，不写到源码目录
  set(output ${CMAKE_CURRENT_BINARY_DIR}/CodeView)
endif()

# 只生成一个动态库，其中包含全部类型
qt_add_library(code_view SHARED)
qt_add_qml_module(code_view URI CodeView VERSION 1.0
  PLUGIN_TARGET code_view NO_PLUGIN_OPTIONAL
  OUTPUT_DIRECTORY ${output}
  SOURCES highlighter.h highlighter.cpp)
target_link_libraries(code_view PRIVATE Qt6::Quick)
