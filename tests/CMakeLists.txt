# The BloomTest self-test suite.
#
# bloomtest           the suite itself: every facility the framework offers is exercised here.
# bloomtest_fixture   a program of deliberately misbehaving tests that cli_tests.cpp runs as a
#                     child process. It is not registered with CTest: it fails by design.

add_executable(bloomtest_fixture fixture/scenarios.cpp fixture/audit_scenarios.cpp)
target_link_libraries(bloomtest_fixture PRIVATE BloomTest::BloomTest)

bloomtest_add_test(bloomtest
  registry_audit_tests.cpp
  audit_tests.cpp
  assertion_tests.cpp
  cli_tests.cpp
  environment_tests.cpp
  filesystem_tests.cpp
  json_tests.cpp
  print_tests.cpp
  process_tests.cpp
  runner_tests.cpp
  text_tests.cpp
)

target_compile_definitions(bloomtest PRIVATE
  BLOOMTEST_FIXTURE_EXECUTABLE="$<TARGET_FILE:bloomtest_fixture>")

# The public headers must stay clean under the warnings a consumer is likely to enable.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|AppleClang|GNU")
  target_compile_options(bloomtest PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()
