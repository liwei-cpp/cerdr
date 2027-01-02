cmake_minimum_required(VERSION 3.25)
project(cerdr VERSION 0.1.1 LANGUAGES C CXX)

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
option(CERDR_MEMORY_CHECK "加上内存和未定义行为的检查，供 scripts/memory_check.py 使用" OFF)
if(CERDR_MEMORY_CHECK)
  # 加上检查以后 GCC 看不清 std::function 里的变量，标准库自己的代码也会警告“可能没有初始化”。平常的编译仍然查
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -O1 -Wno-maybe-uninitialized)
  add_link_options(-fsanitize=address,undefined)
endif()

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
add_library(cerdr_common STATIC src/common/paths.cpp src/common/launch.cpp src/common/process.cpp src/common/git_place.cpp src/common/language.cpp src/common/say.cpp)
target_include_directories(cerdr_common PUBLIC src)
target_include_directories(cerdr_common SYSTEM PUBLIC third_party)

add_executable(cerdr-server
  src/server/main.cpp src/server/server.cpp src/server/connection.cpp
  src/server/terminal.cpp src/server/pty.cpp src/server/status.cpp
  src/server/hub.cpp src/server/machines.cpp src/server/terminals.cpp src/server/session.cpp
  src/server/files.cpp src/server/documents.cpp src/server/image_files.cpp src/server/catalog.cpp src/server/catalog_data.cpp src/server/catalog_files.cpp src/server/config_reader.cpp src/server/style_files.cpp src/server/layout_files.cpp src/server/layout_options.cpp src/server/config_fields.cpp src/server/interface_version.cpp src/server/themes.cpp src/server/choices.cpp src/server/arrangement.cpp src/server/workspace.cpp src/server/workspaces.cpp
  src/server/calls.cpp src/server/commands.cpp src/server/languages.cpp src/server/worktrees.cpp src/server/worktree_job.cpp src/server/worktree_clean.cpp src/server/job.cpp src/server/installs.cpp src/server/styles.cpp src/server/package_job.cpp src/server/git_run.cpp src/server/fields.cpp
  src/server/agent_guide.cpp src/server/claude_hook.cpp src/server/crashes.cpp src/server/sounds.cpp src/server/resume.cpp src/server/restore.cpp src/server/background.cpp src/server/text_file.cpp)
target_link_libraries(cerdr-server PRIVATE cerdr_common ghostty_vt PkgConfig::UV util)

# 自带的 mod、功能和 layout 是普通文件，与用户安装的用同样的方式加载。
# 复制而不是链接，这样修改到一半的源文件不会影响正在使用的程序
set(bundled ${CMAKE_BINARY_DIR}/share/cerdr)
file(GLOB_RECURSE bundled_files CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/mods/* ${CMAKE_SOURCE_DIR}/functions/*
  ${CMAKE_SOURCE_DIR}/layouts/* ${CMAKE_SOURCE_DIR}/themes/* ${CMAKE_SOURCE_DIR}/integrations/*
  ${CMAKE_SOURCE_DIR}/sounds/* ${CMAKE_SOURCE_DIR}/guides/* ${CMAKE_SOURCE_DIR}/i18n/* ${CMAKE_SOURCE_DIR}/triggers.json ${CMAKE_SOURCE_DIR}/controls.json)
add_custom_command(OUTPUT ${bundled}/.copied
  COMMAND ${CMAKE_COMMAND} -E rm -rf ${bundled}.new
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/mods ${bundled}.new/mods
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/functions ${bundled}.new/functions
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/layouts ${bundled}.new/layouts
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/themes ${bundled}.new/themes
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/integrations ${bundled}.new
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/sounds ${bundled}.new/sounds
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/guides ${bundled}.new/guides
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/i18n ${bundled}.new/i18n
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/triggers.json ${CMAKE_SOURCE_DIR}/controls.json ${bundled}.new
  COMMAND ${CMAKE_COMMAND} -E touch ${bundled}.new/.copied
  COMMAND ${CMAKE_COMMAND} -E rm -rf ${bundled}
  COMMAND ${CMAKE_COMMAND} -E rename ${bundled}.new ${bundled}
  DEPENDS ${bundled_files})
add_custom_target(bundled ALL DEPENDS ${bundled}/.copied)
add_dependencies(cerdr-server bundled)

if(CERDR_MEMORY_CHECK)  # 后台程序的输出没有人看，发现问题就结束，测试因此失败
  target_compile_options(cerdr-server PRIVATE -fno-sanitize-recover=undefined)
endif()
target_compile_definitions(cerdr-server PRIVATE CERDR_VERSION="${PROJECT_VERSION}")

add_executable(cerdr src/cli/main.cpp src/cli/agent.cpp src/cli/functions.cpp src/cli/hook.cpp)
target_link_libraries(cerdr PRIVATE cerdr_common)

enable_testing()

# 没有图形界面的机器可以关闭，只构建 server 和命令行
option(CERDR_WINDOW "构建窗口程序" ON)
if(CERDR_WINDOW)
  find_package(Qt6 6.7 REQUIRED COMPONENTS Quick Network Test OPTIONAL_COMPONENTS DBus)
  qt_standard_project_setup(REQUIRES 6.7)
  # 每个 QML 模块是一个库，程序和测试使用同一份。模块划分见 docs/architecture.md 第 1 节
  function(cerdr_qml_module target uri dir)
    cmake_parse_arguments(ARG "" "" "SOURCES;QML;ICONS" ${ARGN})
    string(REPLACE "." "/" path ${uri})
    set(sources ${ARG_SOURCES})
    list(TRANSFORM sources PREPEND ${dir}/)
    set(qml)
    foreach(name ${ARG_QML})
      list(APPEND qml ${dir}/${name}.qml)
      set_source_files_properties(${dir}/${name}.qml PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
    endforeach()
    set(icons)
    foreach(name ${ARG_ICONS})
      list(APPEND icons ${dir}/${name}.svg)
      set_source_files_properties(${dir}/${name}.svg PROPERTIES QT_RESOURCE_ALIAS ${name}.svg)
    endforeach()
    qt_add_library(${target} STATIC)
    qt_add_qml_module(${target} URI ${uri} VERSION 1.0 RESOURCE_PREFIX /qt/qml
      OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/${path} SOURCES ${sources} QML_FILES ${qml} RESOURCES ${icons})
    target_include_directories(${target} PUBLIC ${dir})
  endfunction()

  # 公开接口：mod 只能使用这个模块
  cerdr_qml_module(cerdr_api Cerdr src/window/api SOURCES
    cerdr_api.h cerdr_api.cpp theme.h theme.cpp look.h look.cpp icon.h icon.cpp object_list.h status.h terminals.h terminals.cpp workspaces.h workspaces.cpp
    agents.h agents.cpp agent_guide.h agent_guide.cpp edit_confirm.h edit_confirm.cpp styles.h styles.cpp worktrees.h worktrees.cpp compare.h compare.cpp panel.h panel.cpp terminal_view.h terminal_view.cpp
    terminal_painter.h terminal_painter.cpp catalog.h catalog.cpp server_link.h server_link.cpp keys.h keys.cpp
    callback.h callback.cpp clipboard_image.h clipboard_image.cpp links.h links.cpp path_kinds.h path_kinds.cpp file_watch.h file_watch.cpp language_servers.h language_servers.cpp show_file.h show_file.cpp translator.h translator.cpp watchdog.h watchdog.cpp
    QML Part PartLayers PartText ListRow TextButton IconButton CheckMark InputField PopupBox Outside PopupMenu SideNote ScrollMark ChoiceRow WorktreeList StateWords NameEdit AgentRow NoticeBar WebPage WebFind)
  target_link_libraries(cerdr_api PUBLIC cerdr_common Qt6::Quick Qt6::Network)
  # mod 的网页也能使用的部分，网址是 qrc:///cerdr/<文件名>。markdown.js 中包括它用到的几个库
  set(web ${CMAKE_SOURCE_DIR}/web)
  set(web_libraries ${CMAKE_SOURCE_DIR}/third_party/web)
  if(NOT EXISTS ${web_libraries}/version)
    message(FATAL_ERROR "没有找到显示 Markdown 的库，请先运行 scripts/setup.sh")
  endif()
  set(web_parts ${web_libraries}/markdown-it.min.js ${web_libraries}/purify.min.js ${web_libraries}/highlight.min.js ${web}/markdown.js)
  set(web_joined ${CMAKE_BINARY_DIR}/web/markdown.js)
  add_custom_command(OUTPUT ${web_joined} COMMAND ${CMAKE_COMMAND} -DTO=${web_joined} -P ${web}/join.cmake ${web_parts}
    DEPENDS ${web_parts} ${web}/join.cmake)
  set_source_files_properties(${web_joined} PROPERTIES QT_RESOURCE_ALIAS markdown.js)
  set_source_files_properties(${web}/markdown.css PROPERTIES QT_RESOURCE_ALIAS markdown.css)
  set_source_files_properties(${web_libraries}/mermaid.min.js PROPERTIES QT_RESOURCE_ALIAS mermaid.min.js)
  qt_add_resources(cerdr_api web PREFIX /cerdr FILES ${web_joined} ${web}/markdown.css ${web_libraries}/mermaid.min.js)
  if(TARGET Qt6::DBus)  # 用来在文件管理器中显示文件
    target_link_libraries(cerdr_api PRIVATE Qt6::DBus)
    target_compile_definitions(cerdr_api PRIVATE CERDR_DBUS)
  endif()
  # 窗口框架，mod 不能使用
  cerdr_qml_module(cerdr_shell Cerdr.Shell src/window/shell SOURCES
    shell.h shell.cpp panel_host.h panel_host.cpp plugins.h plugins.cpp pointer_watch.h pointer_watch.cpp
    QML Main PanelArea PanelSlot Backdrop DialogBox Question MissingMods Packages Disconnected Unusable WorkspaceView
    ICONS mod layout)
  target_link_libraries(cerdr_shell PUBLIC cerdr_api)
  set(window_libraries cerdr_shell cerdr_shellplugin cerdr_api cerdr_apiplugin)

  qt_add_executable(cerdr-window src/window/main.cpp)
  target_link_libraries(cerdr-window PRIVATE ${window_libraries})
  # Qt 会在整个源码目录中找用到的 QML 模块，包括 mods。它们在运行时才加载，不能成为窗口程序的依赖
  set_target_properties(cerdr-window PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)

  # 窗口测试。每个程序启动自己的 server，可以同时运行；speed 测量速度，要单独运行
  set(window_tests terminal workspaces agents layouts worktrees mods review help settings packages translation appearance spacing speed)
  qt_add_library(window_test STATIC tests/window/window_test.h tests/window/window_test.cpp)
  target_link_libraries(window_test PUBLIC ${window_libraries} Qt6::Test)
  target_include_directories(window_test PUBLIC tests/window)
  target_compile_definitions(window_test PUBLIC CERDR_EXAMPLES="${CMAKE_SOURCE_DIR}/examples"
    CERDR_DOCS="${CMAKE_SOURCE_DIR}/docs" CERDR_SCRIPTS="${CMAKE_SOURCE_DIR}/scripts"
    CERDR_PLUGINS="${CMAKE_BINARY_DIR}/plugins")
  # 带有 C++ 部分的 mod：示例，以及一个会使窗口崩溃的
  add_subdirectory(examples/mods/code-view ${CMAKE_BINARY_DIR}/plugins/code-view)
  qt_add_library(crash_mod SHARED)
  qt_add_qml_module(crash_mod URI CrashMod VERSION 1.0 PLUGIN_TARGET crash_mod NO_PLUGIN_OPTIONAL
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugins/crash-mod/CrashMod SOURCES tests/window/crash_mod/crash.h)
  target_include_directories(crash_mod PRIVATE tests/window/crash_mod)
  target_link_libraries(crash_mod PRIVATE Qt6::Quick)
  option(CERDR_VIRTUAL_DISPLAY "没有显卡时，显卡绘制的测试在虚拟显示器 Xvfb 里运行" OFF)
  if(CERDR_VIRTUAL_DISPLAY)
    set(gpu_display ${CMAKE_SOURCE_DIR}/tests/window/virtual_display.sh)
  endif()
  function(cerdr_window_test name source)
    qt_add_executable(${name}_test ${source})
    target_link_libraries(${name}_test PRIVATE window_test)
    set_target_properties(${name}_test PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
    add_test(NAME window-${name} COMMAND ${name}_test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})  # 第一个工作区在这里
    set_tests_properties(window-${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
      ENVIRONMENT_MODIFICATION "DISPLAY=unset:;WAYLAND_DISPLAY=unset:")  # 网页内核会连接用户桌面的显示器
    if(NOT name STREQUAL speed)  # 用显卡绘制再运行一遍
      add_test(NAME gpu-${name} COMMAND ${gpu_display} $<TARGET_FILE:${name}_test> WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
      set_tests_properties(gpu-${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=rhi;QTWEBENGINE_CHROMIUM_FLAGS=--disable-gpu")
    endif()
  endfunction()
  foreach(name ${window_tests})
    cerdr_window_test(${name} tests/window/${name}_test.cpp)
  endforeach()
  set_tests_properties(window-speed PROPERTIES RUN_SERIAL TRUE)
  # 仓库 cerdr-mods 中的 mod 也用这里的公共部分测试：cmake -DCERDR_MODS=<它的目录>
  set(CERDR_MODS "" CACHE PATH "cerdr-mods 的目录，同时编译它的测试")
  if(CERDR_MODS)
    add_subdirectory(${CERDR_MODS}/tests ${CMAKE_BINARY_DIR}/cerdr-mods)
  endif()
endif()

add_test(NAME translations COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/translation_check.py ${CMAKE_SOURCE_DIR})
add_test(NAME interface COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/interface_check.py ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR})
add_test(NAME no-qt-in-server COMMAND ${CMAKE_SOURCE_DIR}/tests/no_qt.sh
  $<TARGET_FILE:cerdr-server> $<TARGET_FILE:cerdr>)
# 终端在本机，以及在有延迟的“模拟远程”上，各运行一遍（docs/architecture.md 第 5 节）
foreach(where local remote)
  foreach(topic protocol worktree document language sound theme layout layout_options style settings translation version package)
    add_test(NAME ${topic}-${where} COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tests/${topic}_test.py
      $<TARGET_FILE:cerdr-server> ${where})
  endforeach()
endforeach()
