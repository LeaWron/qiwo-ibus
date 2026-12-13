cmake_minimum_required(VERSION 3.10)
project(qiwo-ibus)

# 产品版本。原先是 2.0.0——那是上游 ibus-rime 的版本，跟着 fork 一路留了下来，
# 而齐我的 Linux 端一次都没发布过。助手要拿本机已装版本跟 ibus-v* 比对，读到
# 2.0.0 会得出「本地更新」，于是永远不提示升级。
#
# 各端版本独立递增（win-v* / mac-v* / android-v* / ibus-v* 互不相干），
# 所以 Linux 从 0.1.0 起，而不是跟着 Windows 的 0.2.x。
#
# 发版时改这里，并打同版本的 tag：git tag ibus-v0.1.13（历史 lin-v0.1.0 至 lin-v0.1.9 保持兼容）
set(qiwo_ibus_version 0.1.13)

option(BUILD_STATIC "Build Rime using static libraries" OFF)
option(BUILD_TESTING "Build qiwo-ibus tests" ON)
set(QIWO_RIME_SYNC_BIN "" CACHE FILEPATH "Path to a prebuilt shared qiwo-rime-sync executable")
set(QIWO_SYNC_CORE_DIR "" CACHE PATH "Path to qiwo-sync-core source tree")
set(QIWO_INPUT_FORMAT_CORE_DIR "" CACHE PATH "Path to qiwo-input-format-core source tree")

include(GNUInstallDirs)
include(CTest)

# 曾经是 set(CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)，唯一的用途是
# cmake/FindRimeData.cmake——探测发行版共用的 rime-data 目录。共享层改由
# 齐我自己分发（QIWO_RIME_DATA_DIR）之后不再需要探测，模块与路径一并删除。
# find_package(Rime) 走的是 librime-dev 装的 /usr/share/cmake/rime/RimeConfig.cmake
# （CONFIG 模式），不经过 CMAKE_MODULE_PATH。

include(${CMAKE_ROOT}/Modules/FindPkgConfig.cmake)
pkg_check_modules(IBus REQUIRED ibus-1.0)
if(IBus_FOUND)
  include_directories(${IBus_INCLUDE_DIRS})
  link_directories(${IBus_LIBRARY_DIRS})
endif(IBus_FOUND)

pkg_check_modules(LIBNOTIFY REQUIRED libnotify)
if (LIBNOTIFY_FOUND)
  include_directories(${LIBNOTIFY_INCLUDE_DIRS})
  link_directories(${LIBNOTIFY_LIBRARY_DIRS})
endif(LIBNOTIFY_FOUND)

pkg_check_modules(GTK REQUIRED gtk+-3.0)
if(GTK_FOUND)
  include_directories(${GTK_INCLUDE_DIRS})
  link_directories(${GTK_LIBRARY_DIRS})
endif(GTK_FOUND)

pkg_check_modules(LIBSECRET REQUIRED libsecret-1)
if(LIBSECRET_FOUND)
  include_directories(${LIBSECRET_INCLUDE_DIRS})
  link_directories(${LIBSECRET_LIBRARY_DIRS})
  add_definitions(-DQIWO_WITH_LIBSECRET)
endif(LIBSECRET_FOUND)

find_package(Rime REQUIRED)
if(Rime_FOUND)
  include_directories(${Rime_INCLUDE_DIR})
endif(Rime_FOUND)

# Qiwo 自带完整的 Rime 数据（qiwo-rime-data：方案、词典、43 个 opencc 文件、
# lua），所以共享层用自己的目录，而不是借发行版共用的 /usr/share/rime-data。
#
# 借共享目录有两个绕不开的问题：
#   1. 往那里装东西会改变同机其他 Rime 前端（fcitx5-rime 等）看到的数据。
#      正因如此 default.yaml 一直被 EXCLUDE 掉（3f5150f），于是 Qiwo 的
#      schema_list、switcher 的 F4 热键、save_options 三样全都装不进去——
#      auto_commit_spacing 的状态在 Linux 上因此从来没被记住过，而
#      357777f 又把原先往用户 default.custom.yaml 写这些设置的代码删了，
#      理由是「设置随数据分发」——对 Windows 成立，对这里不成立。
#   2. 反过来，发行版更新 rime-data 也会覆盖我们装进去的文件。
#
# 用自己的目录后两个问题一起消失，也与 Windows（output\data）和
# macOS（Qiwo.app/Contents/SharedSupport）一致：共享层完全由我们分发。
# 打包者仍可用 -DQIWO_RIME_DATA_DIR=... 覆盖。
if(NOT DEFINED QIWO_RIME_DATA_DIR)
  set(QIWO_RIME_DATA_DIR "${CMAKE_INSTALL_FULL_DATADIR}/qiwo/rime-data")
endif()
message(STATUS "Qiwo shared Rime data dir is \"${QIWO_RIME_DATA_DIR}\"")

set(QIWO_RIME_FROST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/qiwo-rime-data")
if(NOT EXISTS "${QIWO_RIME_FROST_DIR}/rime_frost.schema.yaml")
  message(FATAL_ERROR
    "qiwo-rime-data submodule is not initialized. Run: git submodule update --init --recursive")
endif()

set(qiwo_sync_dir "${CMAKE_INSTALL_FULL_DATADIR}/qiwo")
add_definitions(-DQIWO_SYNC_DIR="${qiwo_sync_dir}")

if(NOT QIWO_SYNC_CORE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/qiwo-sync-core/Cargo.toml")
  set(QIWO_SYNC_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/qiwo-sync-core"
      CACHE PATH "Path to qiwo-sync-core source tree" FORCE)
elseif(NOT QIWO_SYNC_CORE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../qiwo-sync-core/Cargo.toml")
  set(QIWO_SYNC_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../qiwo-sync-core"
      CACHE PATH "Path to qiwo-sync-core source tree" FORCE)
endif()
if(QIWO_RIME_SYNC_BIN)
  get_filename_component(QIWO_RIME_SYNC_BIN "${QIWO_RIME_SYNC_BIN}" ABSOLUTE)
endif()
if(QIWO_SYNC_CORE_DIR)
  get_filename_component(QIWO_SYNC_CORE_DIR "${QIWO_SYNC_CORE_DIR}" ABSOLUTE)
endif()

set(QIWO_RIME_SYNC_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/qiwo-rime-sync")
if(QIWO_RIME_SYNC_BIN)
  if(NOT EXISTS "${QIWO_RIME_SYNC_BIN}")
    message(FATAL_ERROR
      "QIWO_RIME_SYNC_BIN does not exist: ${QIWO_RIME_SYNC_BIN}. "
      "Pass a valid prebuilt qiwo-rime-sync executable or use QIWO_SYNC_CORE_DIR.")
  endif()
  add_custom_command(
    OUTPUT "${QIWO_RIME_SYNC_OUTPUT}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${QIWO_RIME_SYNC_BIN}" "${QIWO_RIME_SYNC_OUTPUT}"
    DEPENDS "${QIWO_RIME_SYNC_BIN}"
    COMMENT "Staging prebuilt shared qiwo-rime-sync"
    VERBATIM)
  add_custom_target(qiwo-rime-sync-tool ALL DEPENDS "${QIWO_RIME_SYNC_OUTPUT}")
else()
  if(NOT QIWO_SYNC_CORE_DIR OR NOT EXISTS "${QIWO_SYNC_CORE_DIR}/Cargo.toml")
    message(FATAL_ERROR
      "qiwo-sync-core source tree was not found. "
      "Set QIWO_SYNC_CORE_DIR to a directory containing Cargo.toml, "
      "or set QIWO_RIME_SYNC_BIN to a prebuilt shared qiwo-rime-sync executable.")
  endif()
  find_program(CARGO_EXECUTABLE cargo)
  if(NOT CARGO_EXECUTABLE)
    message(FATAL_ERROR
      "cargo was not found. Install Rust/Cargo or set QIWO_RIME_SYNC_BIN "
      "to a prebuilt shared qiwo-rime-sync executable.")
  endif()
  find_program(RUSTC_EXECUTABLE rustc)
  if(NOT RUSTC_EXECUTABLE)
    message(FATAL_ERROR
      "rustc was not found. Install Rust/Cargo or set QIWO_RIME_SYNC_BIN "
      "to a prebuilt shared qiwo-rime-sync executable.")
  endif()
  set(QIWO_MIN_RUST_VERSION "1.85.0")
  execute_process(
    COMMAND "${CARGO_EXECUTABLE}" --version
    OUTPUT_VARIABLE QIWO_CARGO_VERSION_OUTPUT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" QIWO_CARGO_VERSION
         "${QIWO_CARGO_VERSION_OUTPUT}")
  if(NOT QIWO_CARGO_VERSION OR QIWO_CARGO_VERSION VERSION_LESS QIWO_MIN_RUST_VERSION)
    message(FATAL_ERROR
      "cargo ${QIWO_CARGO_VERSION_OUTPUT} is too old. qiwo-sync-core uses "
      "Rust 2024 edition and requires Rust/Cargo >= ${QIWO_MIN_RUST_VERSION}. "
      "Install a current Rust toolchain with rustup, or set QIWO_RIME_SYNC_BIN "
      "to a prebuilt shared qiwo-rime-sync executable.")
  endif()
  execute_process(
    COMMAND "${RUSTC_EXECUTABLE}" --version
    OUTPUT_VARIABLE QIWO_RUSTC_VERSION_OUTPUT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" QIWO_RUSTC_VERSION
         "${QIWO_RUSTC_VERSION_OUTPUT}")
  if(NOT QIWO_RUSTC_VERSION OR QIWO_RUSTC_VERSION VERSION_LESS QIWO_MIN_RUST_VERSION)
    message(FATAL_ERROR
      "rustc ${QIWO_RUSTC_VERSION_OUTPUT} is too old. qiwo-sync-core uses "
      "Rust 2024 edition and requires Rust/Cargo >= ${QIWO_MIN_RUST_VERSION}. "
      "Install a current Rust toolchain with rustup, or set QIWO_RIME_SYNC_BIN "
      "to a prebuilt shared qiwo-rime-sync executable.")
  endif()
  add_custom_target(qiwo-rime-sync-tool ALL
    BYPRODUCTS "${QIWO_RIME_SYNC_OUTPUT}"
    COMMAND "${CARGO_EXECUTABLE}" build --release
            --target-dir "${CMAKE_CURRENT_BINARY_DIR}/cargo-sync"
            --manifest-path "${QIWO_SYNC_CORE_DIR}/Cargo.toml"
            -p qiwo-rime-sync
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_BINARY_DIR}/cargo-sync/release/qiwo-rime-sync"
            "${QIWO_RIME_SYNC_OUTPUT}"
    WORKING_DIRECTORY "${QIWO_SYNC_CORE_DIR}"
    COMMENT "Building shared qiwo-rime-sync from qiwo-sync-core"
    VERBATIM)
endif()

if(NOT QIWO_INPUT_FORMAT_CORE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/qiwo-input-format-core/Cargo.toml")
  set(QIWO_INPUT_FORMAT_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/qiwo-input-format-core"
      CACHE PATH "Path to qiwo-input-format-core source tree" FORCE)
elseif(NOT QIWO_INPUT_FORMAT_CORE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../qiwo-input-format-core/Cargo.toml")
  set(QIWO_INPUT_FORMAT_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../qiwo-input-format-core"
      CACHE PATH "Path to qiwo-input-format-core source tree" FORCE)
endif()
if(QIWO_INPUT_FORMAT_CORE_DIR)
  get_filename_component(QIWO_INPUT_FORMAT_CORE_DIR "${QIWO_INPUT_FORMAT_CORE_DIR}" ABSOLUTE)
endif()
if(NOT QIWO_INPUT_FORMAT_CORE_DIR OR NOT EXISTS "${QIWO_INPUT_FORMAT_CORE_DIR}/Cargo.toml")
  message(FATAL_ERROR
    "qiwo-input-format-core source tree was not found. "
    "Set QIWO_INPUT_FORMAT_CORE_DIR to a directory containing Cargo.toml.")
endif()

set(QIWO_INPUT_FORMAT_CRATE_DIR "${QIWO_INPUT_FORMAT_CORE_DIR}/qiwo-input-format")
set(QIWO_INPUT_FORMAT_INCLUDE_DIR "${QIWO_INPUT_FORMAT_CRATE_DIR}/include")
if(NOT EXISTS "${QIWO_INPUT_FORMAT_INCLUDE_DIR}/qiwo_input_format.h")
  message(FATAL_ERROR
    "qiwo-input-format C ABI header was not found under "
    "${QIWO_INPUT_FORMAT_INCLUDE_DIR}.")
endif()

if(NOT CARGO_EXECUTABLE)
  find_program(CARGO_EXECUTABLE cargo)
endif()
if(NOT CARGO_EXECUTABLE)
  message(FATAL_ERROR
    "cargo was not found. Install Rust/Cargo to build qiwo-input-format-core.")
endif()
if(NOT RUSTC_EXECUTABLE)
  find_program(RUSTC_EXECUTABLE rustc)
endif()
if(NOT RUSTC_EXECUTABLE)
  message(FATAL_ERROR
    "rustc was not found. Install Rust/Cargo to build qiwo-input-format-core.")
endif()
if(NOT DEFINED QIWO_MIN_RUST_VERSION)
  set(QIWO_MIN_RUST_VERSION "1.85.0")
endif()
execute_process(
  COMMAND "${CARGO_EXECUTABLE}" --version
  OUTPUT_VARIABLE QIWO_INPUT_FORMAT_CARGO_VERSION_OUTPUT
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET)
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" QIWO_INPUT_FORMAT_CARGO_VERSION
       "${QIWO_INPUT_FORMAT_CARGO_VERSION_OUTPUT}")
if(NOT QIWO_INPUT_FORMAT_CARGO_VERSION OR QIWO_INPUT_FORMAT_CARGO_VERSION VERSION_LESS QIWO_MIN_RUST_VERSION)
  message(FATAL_ERROR
    "cargo ${QIWO_INPUT_FORMAT_CARGO_VERSION_OUTPUT} is too old. "
    "qiwo-input-format-core uses Rust 2024 edition and requires "
    "Rust/Cargo >= ${QIWO_MIN_RUST_VERSION}. Install a current Rust toolchain "
    "with rustup.")
endif()
execute_process(
  COMMAND "${RUSTC_EXECUTABLE}" --version
  OUTPUT_VARIABLE QIWO_INPUT_FORMAT_RUSTC_VERSION_OUTPUT
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET)
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" QIWO_INPUT_FORMAT_RUSTC_VERSION
       "${QIWO_INPUT_FORMAT_RUSTC_VERSION_OUTPUT}")
if(NOT QIWO_INPUT_FORMAT_RUSTC_VERSION OR QIWO_INPUT_FORMAT_RUSTC_VERSION VERSION_LESS QIWO_MIN_RUST_VERSION)
  message(FATAL_ERROR
    "rustc ${QIWO_INPUT_FORMAT_RUSTC_VERSION_OUTPUT} is too old. "
    "qiwo-input-format-core uses Rust 2024 edition and requires "
    "Rust/Cargo >= ${QIWO_MIN_RUST_VERSION}. Install a current Rust toolchain "
    "with rustup.")
endif()

set(QIWO_INPUT_FORMAT_LIBRARY_NAME
    "${CMAKE_SHARED_LIBRARY_PREFIX}qiwo_input_format${CMAKE_SHARED_LIBRARY_SUFFIX}")
set(QIWO_INPUT_FORMAT_CARGO_OUTPUT
    "${CMAKE_CURRENT_BINARY_DIR}/cargo-format/release/${QIWO_INPUT_FORMAT_LIBRARY_NAME}")
set(QIWO_INPUT_FORMAT_OUTPUT
    "${CMAKE_CURRENT_BINARY_DIR}/${QIWO_INPUT_FORMAT_LIBRARY_NAME}")
add_custom_target(qiwo-input-format-lib ALL
  BYPRODUCTS "${QIWO_INPUT_FORMAT_OUTPUT}"
  COMMAND "${CARGO_EXECUTABLE}" build --release
          --target-dir "${CMAKE_CURRENT_BINARY_DIR}/cargo-format"
          --manifest-path "${QIWO_INPUT_FORMAT_CORE_DIR}/Cargo.toml"
          -p qiwo-input-format
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
          "${QIWO_INPUT_FORMAT_CARGO_OUTPUT}"
          "${QIWO_INPUT_FORMAT_OUTPUT}"
  WORKING_DIRECTORY "${QIWO_INPUT_FORMAT_CORE_DIR}"
  COMMENT "Building shared qiwo_input_format from qiwo-input-format-core"
  VERBATIM)
add_library(qiwo_input_format SHARED IMPORTED GLOBAL)
set_target_properties(qiwo_input_format PROPERTIES
  IMPORTED_LOCATION "${QIWO_INPUT_FORMAT_OUTPUT}"
  INTERFACE_INCLUDE_DIRECTORIES "${QIWO_INPUT_FORMAT_INCLUDE_DIR}")

set(ibus_rime_icons_dir "${CMAKE_INSTALL_FULL_DATADIR}/qiwo/icons")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/rime_config.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/rime_config.h"
  @ONLY)

include_directories("${CMAKE_CURRENT_BINARY_DIR}")

if(BUILD_STATIC)
  find_package(ICU REQUIRED uc)
  if(ICU_FOUND)
    set(RIME_DEPS ${RIME_DEPS} ${ICU_LIBRARIES})
  endif()

  link_directories(${PROJECT_SOURCE_DIR}/lib)
  set(RIME_DEPS ${RIME_DEPS} m stdc++ pthread
      libboost_filesystem.a libboost_locale.a libboost_regex.a libboost_signals.a libboost_system.a libboost_thread.a
      libglog.a libleveldb.a libmarisa.a libopencc.a libyaml-cpp.a)
endif(BUILD_STATIC)

set(IBUS_RIME_SRC
  rime_engine.c
  rime_main.c
  rime_settings.c
  qiwo_webdav_config.c
  qiwo_sync_command.c
  qiwo_native_sync.c
  qiwo_sync_ipc.c
  qiwo_input_format_bridge.c)
add_executable(ibus-engine-rime ${IBUS_RIME_SRC})
add_dependencies(ibus-engine-rime qiwo-input-format-lib)
target_include_directories(ibus-engine-rime PRIVATE
  "${QIWO_INPUT_FORMAT_INCLUDE_DIR}")
target_link_libraries(ibus-engine-rime ${IBus_LIBRARIES} ${LIBNOTIFY_LIBRARIES} ${LIBSECRET_LIBRARIES} ${Rime_LIBRARIES} ${RIME_DEPS} qiwo_input_format)
set_target_properties(ibus-engine-rime PROPERTIES
  OUTPUT_NAME "ibus-engine-qiwo"
  INSTALL_RPATH "\$ORIGIN")

add_executable(qiwo-webdav-settings
  qiwo_webdav_settings.c
  qiwo_webdav_config.c
  qiwo_sync_command.c
  qiwo_sync_ipc.c)
target_link_libraries(qiwo-webdav-settings ${GTK_LIBRARIES} ${LIBSECRET_LIBRARIES})

configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/qiwo.xml.in"
  "${CMAKE_CURRENT_BINARY_DIR}/qiwo.xml"
  @ONLY)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/qiwo-webdav-settings.desktop.in"
  "${CMAKE_CURRENT_BINARY_DIR}/qiwo-webdav-settings.desktop"
  @ONLY)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qiwo.xml" DESTINATION "${CMAKE_INSTALL_DATADIR}/ibus/component")
install(TARGETS ibus-engine-rime DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/qiwo")
install(TARGETS qiwo-webdav-settings DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qiwo-webdav-settings.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(DIRECTORY icons DESTINATION "${CMAKE_INSTALL_DATADIR}/qiwo" FILES_MATCHING PATTERN "*.png")
install(PROGRAMS "${QIWO_RIME_SYNC_OUTPUT}" DESTINATION "${CMAKE_INSTALL_DATADIR}/qiwo")
install(FILES "${QIWO_INPUT_FORMAT_OUTPUT}" DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/qiwo")
install(DIRECTORY "${QIWO_RIME_FROST_DIR}/" DESTINATION "${QIWO_RIME_DATA_DIR}"
  FILES_MATCHING
  PATTERN "*.yaml"
  PATTERN "*.txt"
  PATTERN "*.json"
  PATTERN "*.ocd2"
  PATTERN "*.gram"
  # 两个主力方案及其内部依赖均需要随包安装共享 Lua 脚本。
  PATTERN "*.lua"
  PATTERN ".git*" EXCLUDE
  PATTERN ".github" EXCLUDE
  PATTERN "tools" EXCLUDE
  PATTERN "optional_dicts" EXCLUDE
  PATTERN "qiwo_grammar.wanxiang.yaml" EXCLUDE
  PATTERN "qiwo_platform.desktop.yaml" EXCLUDE
  PATTERN "qiwo_platform.yaml" EXCLUDE
  PATTERN "README.md" EXCLUDE
  PATTERN "LICENSE" EXCLUDE)

# 内置数据是 GPL-3.0：§4 要求许可证随分发，§5(a) 要求声明改动。
# 与 Windows 的 build.bat（LICENSE.rime-data.txt + QIWO-CHANGES.md）保持一致。
install(FILES "${QIWO_RIME_FROST_DIR}/LICENSE"
  DESTINATION "${QIWO_RIME_DATA_DIR}" RENAME "LICENSE.rime-data.txt")
# 桌面平台层仅安装覆盖版；目录安装排除根版本，避免相同时间戳导致覆盖被跳过。
install(FILES "${QIWO_RIME_FROST_DIR}/qiwo_platform.desktop.yaml"
  DESTINATION "${QIWO_RIME_DATA_DIR}" RENAME "qiwo_platform.yaml")
install(FILES "${QIWO_RIME_FROST_DIR}/QIWO-CHANGES.md" DESTINATION "${QIWO_RIME_DATA_DIR}")

install(FILES ibus_rime.yaml DESTINATION "${QIWO_RIME_DATA_DIR}")

# 已装版本的探测渠道。齐我助手要拿它跟分发仓的 ibus-v* 比对，Windows 读注册表
# 的 DisplayVersion、macOS 读 Info.plist 的 CFBundleVersion，Linux 此前没有
# 对应的东西——助手源码里 installed_ime_version() 的 Linux 分支直接返回 None，
# 注释写着「Linux 暂无版本探测渠道」。一个纯文本文件是这里最省事也最稳的形式。
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/VERSION" "${qiwo_ibus_version}
")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/VERSION"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/qiwo")

if(BUILD_TESTING)
  enable_testing()

  add_test(NAME sync_core_packaging
           COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sync_core_packaging.sh")
  add_test(NAME install_linux_sync_core
           COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_install_linux_sync_core.sh")
  add_test(NAME sync_core_dependencies
           COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sync_core_dependencies.sh")
  add_test(NAME sync_core_file_selector
           COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sync_core_file_selector.sh")
  set_tests_properties(sync_core_file_selector PROPERTIES
    ENVIRONMENT "QIWO_SYNC_CORE_DIR=${QIWO_SYNC_CORE_DIR}")
  add_test(NAME input_format_packaging
           COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_input_format_packaging.sh")
  add_test(NAME switcher_auto_spacing_option
           COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_switcher_auto_spacing_option.sh")

  add_executable(test_qiwo_webdav_config
    tests/test_qiwo_webdav_config.c
    qiwo_webdav_config.c)
  target_include_directories(test_qiwo_webdav_config PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(test_qiwo_webdav_config ${LIBSECRET_LIBRARIES})
  add_test(NAME qiwo_webdav_config COMMAND test_qiwo_webdav_config)

  add_executable(test_qiwo_sync_command
    tests/test_qiwo_sync_command.c
    qiwo_sync_command.c
    qiwo_webdav_config.c)
  target_include_directories(test_qiwo_sync_command PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(test_qiwo_sync_command ${LIBSECRET_LIBRARIES})
  add_test(NAME qiwo_sync_command COMMAND test_qiwo_sync_command)

  add_executable(test_rime_settings
    tests/test_rime_settings.c
    rime_settings.c
    qiwo_webdav_config.c)
  target_include_directories(test_rime_settings BEFORE PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/stubs")
  target_include_directories(test_rime_settings PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(test_rime_settings ${LIBSECRET_LIBRARIES})
  add_test(NAME rime_settings COMMAND test_rime_settings)
endif()
