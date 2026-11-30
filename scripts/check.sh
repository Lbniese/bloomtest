#!/usr/bin/env bash
# Build and test every configuration locally.
set -euo pipefail
cd "$(dirname "$0")/.."

for mode in Debug Release asan-ubsan tsan; do
  args=()
  case "$mode" in
    asan-ubsan)
      args+=("-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer")
      args+=("-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined")
      ;;
    tsan)
      args+=("-DCMAKE_CXX_FLAGS=-fsanitize=thread -fno-omit-frame-pointer")
      args+=("-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread")
      ;;
    *)
      args+=("-DCMAKE_BUILD_TYPE=$mode")
      ;;
  esac
  cmake -S . -B "build-$mode" -DBLOOMTEST_BUILD_TESTS=ON -DBLOOMTEST_BUILD_EXAMPLES=ON "${args[@]}"
  cmake --build "build-$mode" --parallel
  ctest --test-dir "build-$mode" --output-on-failure
done

scripts/verify_packaging.sh
