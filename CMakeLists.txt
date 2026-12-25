cmake_minimum_required(VERSION 3.25)
project(cerdr VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()
# 三个程序放在同一个目录，便于互相找到
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_compile_options(-Wall -Wextra)

set(GHOSTTY_VT_DIR ${CMAKE_SOURCE_DIR}/.toolchain/ghostty-vt CACHE PATH "libghostty-vt 的安装目录")
if(NOT EXISTS ${GHOSTTY_VT_DIR}/lib/libghostty-vt.a)
  message(FATAL_ERROR "没有找到 libghostty-vt，请先运行 scripts/setup.sh")
endif()
add_library(ghostty_vt STATIC IMPORTED)
set_target_properties(ghostty_vt PROPERTIES
  IMPORTED_LOCATION ${GHOSTTY_VT_DIR}/lib/libghostty-vt.a
  INTERFACE_INCLUDE_DIRECTORIES ${GHOSTTY_VT_DIR}/include
  INTERFACE_COMPILE_DEFINITIONS GHOSTTY_STATIC)

find_package(PkgConfig REQUIRED)
pkg_check_modules(UV REQUIRED IMPORTED_TARGET libuv)

# 公共部分：协议、地址、路径。不依赖 Qt
add_library(cerdr_common STATIC src/common/paths.cpp src/common/launch.cpp)
target_include_directories(cerdr_common PUBLIC src)
target_include_directories(cerdr_common SYSTEM PUBLIC third_party)

add_executable(cerdr-server
  src/server/main.cpp src/server/server.cpp src/server/connection.cpp
  src/server/terminal.cpp src/server/pty.cpp src/server/status.cpp src/server/git_branch.cpp)
target_link_libraries(cerdr-server PRIVATE cerdr_common ghostty_vt PkgConfig::UV util)

add_executable(cerdr src/cli/main.cpp)
target_link_libraries(cerdr PRIVATE cerdr_common)

# 没有图形界面的机器可以关闭，只构建 server 和命令行
option(CERDR_WINDOW "构建窗口程序" ON)
if(CERDR_WINDOW)
  find_package(Qt6 6.7 REQUIRED COMPONENTS Quick Network Test)
  qt_standard_project_setup(REQUIRES 6.7)
  # 窗口的全部内容放在库里，程序和测试使用同一份
  qt_add_library(cerdr_window_ui STATIC)
  set(window_qml)
  foreach(name Main Terminals Workspace AgentList NewAgent)
    list(APPEND window_qml src/window/qml/${name}.qml)
    set_source_files_properties(src/window/qml/${name}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
  endforeach()
  qt_add_qml_module(cerdr_window_ui URI Cerdr.Window VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    SOURCES src/window/server_link.h src/window/server_link.cpp
            src/window/terminal_view.h src/window/terminal_view.cpp
            src/window/keys.h src/window/keys.cpp
    QML_FILES ${window_qml})
  target_include_directories(cerdr_window_ui PUBLIC src/window)
  target_link_libraries(cerdr_window_ui PUBLIC cerdr_common Qt6::Quick Qt6::Network)

  qt_add_executable(cerdr-window src/window/main.cpp)
  target_link_libraries(cerdr-window PRIVATE cerdr_window_ui cerdr_window_uiplugin)

  qt_add_executable(window_test tests/window_test.cpp)
  target_link_libraries(window_test PRIVATE cerdr_window_ui cerdr_window_uiplugin Qt6::Test)
endif()

enable_testing()
add_test(NAME no-qt-in-server COMMAND ${CMAKE_SOURCE_DIR}/tests/no_qt.sh
  $<TARGET_FILE:cerdr-server> $<TARGET_FILE:cerdr>)
# 终端在本机，以及在有延迟的“模拟远程”上，各运行一遍（docs/architecture.md 第 5 节）
foreach(where local remote)
  add_test(NAME protocol-${where} COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/protocol_test.py
    $<TARGET_FILE:cerdr-server> ${where})
endforeach()
if(CERDR_WINDOW)
  add_test(NAME window COMMAND window_test)
  set_tests_properties(window PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()
