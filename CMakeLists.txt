cmake_minimum_required(VERSION 3.10)
project(qiwo-ibus)

set(qiwo_ibus_version 2.0.0)

option(BUILD_STATIC "Build Rime using static libraries" OFF)
option(BUILD_TESTING "Build qiwo-ibus tests" ON)
set(QIWO_RIME_SYNC_BIN "" CACHE FILEPATH "Path to a prebuilt shared qiwo-rime-sync executable")
set(QIWO_SYNC_CORE_DIR "" CACHE PATH "Path to qiwo-sync-core source tree")
set(QIWO_INPUT_FORMAT_CORE_DIR "" CACHE PATH "Path to qiwo-input-format-core source tree")

include(GNUInstallDirs)
include(CTest)

set(CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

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

if(NOT DEFINED RIME_DATA_DIR)
  find_package(RimeData REQUIRED)
endif(NOT DEFINED RIME_DATA_DIR)
message(STATUS "Precompiler macro RIME_DATA_DIR is set to \"${RIME_DATA_DIR}\"")
add_definitions(-DRIME_DATA_DIR="${RIME_DATA_DIR}")

set(QIWO_RIME_FROST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/rime-frost")
if(NOT EXISTS "${QIWO_RIME_FROST_DIR}/rime_frost.schema.yaml")
  message(FATAL_ERROR
    "rime-frost submodule is not initialized. Run: git submodule update --init --recursive")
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
  add_custom_command(
    OUTPUT "${QIWO_RIME_SYNC_OUTPUT}"
    COMMAND "${CARGO_EXECUTABLE}" build --release
            --manifest-path "${QIWO_SYNC_CORE_DIR}/Cargo.toml"
            -p qiwo-rime-sync
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${QIWO_SYNC_CORE_DIR}/target/release/qiwo-rime-sync"
            "${QIWO_RIME_SYNC_OUTPUT}"
    WORKING_DIRECTORY "${QIWO_SYNC_CORE_DIR}"
    COMMENT "Building shared qiwo-rime-sync from qiwo-sync-core"
    VERBATIM)
endif()
add_custom_target(qiwo-rime-sync-tool ALL DEPENDS "${QIWO_RIME_SYNC_OUTPUT}")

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
    "${QIWO_INPUT_FORMAT_CORE_DIR}/target/release/${QIWO_INPUT_FORMAT_LIBRARY_NAME}")
set(QIWO_INPUT_FORMAT_OUTPUT
    "${CMAKE_CURRENT_BINARY_DIR}/${QIWO_INPUT_FORMAT_LIBRARY_NAME}")
add_custom_command(
  OUTPUT "${QIWO_INPUT_FORMAT_OUTPUT}"
  COMMAND "${CARGO_EXECUTABLE}" build --release
          --manifest-path "${QIWO_INPUT_FORMAT_CORE_DIR}/Cargo.toml"
          -p qiwo-input-format
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
          "${QIWO_INPUT_FORMAT_CARGO_OUTPUT}"
          "${QIWO_INPUT_FORMAT_OUTPUT}"
  WORKING_DIRECTORY "${QIWO_INPUT_FORMAT_CORE_DIR}"
  COMMENT "Building shared qiwo_input_format from qiwo-input-format-core"
  VERBATIM)
add_custom_target(qiwo-input-format-lib ALL DEPENDS "${QIWO_INPUT_FORMAT_OUTPUT}")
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
  qiwo_rime_default_config.c
  qiwo_webdav_config.c
  qiwo_sync_command.c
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
install(DIRECTORY "${QIWO_RIME_FROST_DIR}/" DESTINATION "${RIME_DATA_DIR}"
  FILES_MATCHING
  PATTERN "*.yaml"
  PATTERN "*.dict.yaml"
  PATTERN "*.txt"
  PATTERN "*.json"
  PATTERN "*.ocd2"
  PATTERN "*.gram"
  PATTERN "default.yaml" EXCLUDE
  PATTERN ".git*" EXCLUDE
  PATTERN ".github" EXCLUDE
  PATTERN "README.md" EXCLUDE
  PATTERN "LICENSE" EXCLUDE)
install(FILES ibus_rime.yaml DESTINATION "${RIME_DATA_DIR}")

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

  add_executable(test_qiwo_rime_default_config
    tests/test_qiwo_rime_default_config.c
    qiwo_rime_default_config.c)
  target_include_directories(test_qiwo_rime_default_config PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(test_qiwo_rime_default_config ${LIBSECRET_LIBRARIES})
  add_test(NAME qiwo_rime_default_config COMMAND test_qiwo_rime_default_config)
endif()
