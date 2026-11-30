#!/usr/bin/env bash
set -euo pipefail

source_root="$(cd "$(dirname "$0")/.." && pwd)"
work_root="$(mktemp -d "${TMPDIR:-/tmp}/bloomtest-platform-XXXXXX")"
cmake -S "$source_root" -B "$work_root/build" \
  -DCMAKE_BUILD_TYPE=Release -DBLOOMTEST_BUILD_TESTS=ON -DBLOOMTEST_BUILD_EXAMPLES=ON \
  -DCMAKE_INSTALL_PREFIX="$work_root/install"
cmake --build "$work_root/build" --parallel
ctest --test-dir "$work_root/build" --output-on-failure
cmake --install "$work_root/build"

header_smoke="$work_root/header-smoke.cpp"
while IFS= read -r header; do
  header_name="${header#"$work_root/install/include/"}"
  printf '#include <%s>\nint main() {}\n' "$header_name" > "$header_smoke"
  "${CXX:-c++}" -std=c++20 -Wall -Wextra -Wpedantic -Werror -fsyntax-only \
    -I "$work_root/install/include" "$header_smoke"
done < <(find "$work_root/install/include/bloomtest" -type f -name '*.hpp' | sort)

mkdir -p "$work_root/installed-consumer"
cat > "$work_root/installed-consumer/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.24)
project(BloomTestInstalledConsumer LANGUAGES CXX)
enable_testing()
find_package(BloomTest 0.1 CONFIG REQUIRED)
add_executable(bloomtest_consumer main.cpp)
target_link_libraries(bloomtest_consumer PRIVATE BloomTest::BloomTest)
add_test(NAME bloomtest_consumer COMMAND bloomtest_consumer)
EOF
cat > "$work_root/installed-consumer/main.cpp" <<'EOF'
#include <bloomtest/bloomtest.hpp>

BLOOMTEST("consumer", "installed target works") {
    BLOOMTEST_REQUIRE(true);
}
EOF
cmake -S "$work_root/installed-consumer" -B "$work_root/installed-consumer-build" \
  -DCMAKE_PREFIX_PATH="$work_root/install" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work_root/installed-consumer-build" --parallel
ctest --test-dir "$work_root/installed-consumer-build" --output-on-failure

mkdir -p "$work_root/fetchcontent-consumer"
cat > "$work_root/fetchcontent-consumer/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.24)
project(BloomTestFetchContentConsumer LANGUAGES CXX)
enable_testing()
include(FetchContent)
FetchContent_Declare(BloomTest SOURCE_DIR "${BLOOMTEST_SOURCE_DIR}")
FetchContent_MakeAvailable(BloomTest)
bloomtest_add_test(bloomtest_fetchcontent main.cpp)
EOF
cp "$work_root/installed-consumer/main.cpp" "$work_root/fetchcontent-consumer/main.cpp"
cmake -S "$work_root/fetchcontent-consumer" -B "$work_root/fetchcontent-consumer-build" \
  -DBLOOMTEST_SOURCE_DIR="$source_root" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work_root/fetchcontent-consumer-build" --parallel
ctest --test-dir "$work_root/fetchcontent-consumer-build" --output-on-failure

printf 'BloomTest packaging verification passed, including public headers. Artifacts: %s\n' "$work_root"
