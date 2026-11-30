cmake_minimum_required(VERSION 3.24)

project(BloomTestExamples LANGUAGES CXX)

# A small inventory library, a command-line tool around it, and the tests for both. Everything here
# is generic: it exists to show the framework, and nothing in it comes from any real project.

add_library(inventory inventory/inventory.cpp)
target_include_directories(inventory PUBLIC inventory)
target_compile_features(inventory PUBLIC cxx_std_20)

add_executable(stock_tool inventory/stock_tool.cpp)
target_link_libraries(stock_tool PRIVATE inventory)

bloomtest_add_test(inventory_tests inventory/inventory_tests.cpp)
target_link_libraries(inventory_tests PRIVATE inventory)
target_compile_definitions(inventory_tests PRIVATE STOCK_TOOL="$<TARGET_FILE:stock_tool>")
