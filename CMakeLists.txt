cmake_minimum_required(VERSION 3.24)

project(BloomTest VERSION 0.1.0 LANGUAGES CXX)

option(BLOOMTEST_BUILD_TESTS "Build the BloomTest self-test suite" ON)
option(BLOOMTEST_BUILD_EXAMPLES "Build the BloomTest examples" OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Needs posix_spawn_file_actions_addchdir (POSIX.1-2024) or the _np spelling.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles(
  "#include <spawn.h>\nint main() { posix_spawn_file_actions_t a; posix_spawn_file_actions_init(&a); return posix_spawn_file_actions_addchdir_np(&a, \"/\"); }\n"
  BLOOMTEST_HAVE_SPAWN_CHDIR_NP)
if(NOT BLOOMTEST_HAVE_SPAWN_CHDIR_NP)
  check_cxx_source_compiles(
    "#include <spawn.h>\nint main() { posix_spawn_file_actions_t a; posix_spawn_file_actions_init(&a); return posix_spawn_file_actions_addchdir(&a, \"/\"); }\n"
    BLOOMTEST_HAVE_SPAWN_CHDIR)
endif()
if(NOT BLOOMTEST_HAVE_SPAWN_CHDIR_NP AND NOT BLOOMTEST_HAVE_SPAWN_CHDIR)
  message(FATAL_ERROR "BloomTest requires posix_spawn_file_actions_addchdir or posix_spawn_file_actions_addchdir_np; this platform provides neither.")
endif()

add_library(BloomTest
  src/assertions.cpp
  src/cli.cpp
  src/console_reporter.cpp
  src/environment.cpp
  src/filesystem.cpp
  src/json.cpp
  src/json_reporter.cpp
  src/junit_reporter.cpp
  src/logging.cpp
  src/main.cpp
  src/print.cpp
  src/process.cpp
  src/registry.cpp
  src/runner.cpp
  src/signals.cpp
  src/text.cpp
  src/time.cpp
)
add_library(BloomTest::BloomTest ALIAS BloomTest)

target_compile_features(BloomTest PUBLIC cxx_std_20)
target_include_directories(BloomTest
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(BloomTest PRIVATE BLOOMTEST_BUILDING_LIBRARY=1)
if(BLOOMTEST_HAVE_SPAWN_CHDIR_NP)
  target_compile_definitions(BloomTest PRIVATE BLOOMTEST_HAVE_SPAWN_CHDIR_NP=1)
  # The _np spelling is deprecated on newer SDKs in favour of the standardized name; both do the same job.
  target_compile_options(BloomTest PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang>:-Wno-deprecated-declarations>)
else()
  target_compile_definitions(BloomTest PRIVATE BLOOMTEST_HAVE_SPAWN_CHDIR=1)
endif()

set_target_properties(BloomTest PROPERTIES
  VERSION ${PROJECT_VERSION}
  EXPORT_NAME BloomTest
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
  target_compile_options(BloomTest PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wnon-virtual-dtor -Wundef)
endif()

find_package(Threads REQUIRED)
target_link_libraries(BloomTest PUBLIC Threads::Threads)

install(TARGETS BloomTest EXPORT BloomTestTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
configure_package_config_file(
  cmake/BloomTestConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/BloomTestConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/BloomTest
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/BloomTestConfigVersion.cmake
  COMPATIBILITY SameMajorVersion
)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/BloomTestConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/BloomTestConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/BloomTest
)
install(EXPORT BloomTestTargets
  NAMESPACE BloomTest::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/BloomTest
)

# bloomtest_add_test(<name> [sources...])
function(bloomtest_add_test name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE BloomTest::BloomTest)
  if(COMMAND add_test)
    add_test(NAME ${name} COMMAND ${name})
  endif()
endfunction()

if(BLOOMTEST_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
if(BLOOMTEST_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
