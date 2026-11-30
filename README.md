# BloomTest

A small C++20 test framework. Header-only API, one static library, no dependencies.

```cpp
#include <bloomtest/bloomtest.hpp>

BLOOMTEST("math", "adds numbers") {
    BLOOMTEST_REQUIRE(2 + 2 == 4);
}
```

## Build

Requires a C++20 compiler and POSIX `posix_spawn` with a working-directory action.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

`-DBLOOMTEST_BUILD_EXAMPLES=ON` builds the inventory example. `scripts/check.sh` runs Debug,
Release, ASan+UBSan and TSan locally and then verifies the packaging matrix.

## Use

Installed:

```cmake
include(CTest)
find_package(BloomTest CONFIG REQUIRED)
add_executable(my_tests tests.cpp)
target_link_libraries(my_tests PRIVATE BloomTest::BloomTest)
add_test(NAME my_tests COMMAND my_tests)
```

From source or FetchContent, `bloomtest_add_test(name sources...)` builds the test
executable and registers it with CTest.

## Tests and assertions

| API | Behavior |
| --- | --- |
| `BLOOMTEST(suite, name)` | Registers a test |
| `BLOOMTEST_P(suite, name, values, value)` | One test per value |
| `BLOOMTEST_INIT()` | Runs once before selection; register generated tests here |
| `BLOOMTEST_CHECK(expr)` / `BLOOMTEST_REQUIRE(expr)` | Continue / abort on failure |
| `BLOOMTEST_CHECK_FALSE` / `REQUIRE_FALSE` | Inverted expectation |
| `_CONTAINS`, `_EXCLUDES`, `_MATCHES` | Text checks |
| `_NEAR` | Numeric distance |
| `_THROWS`, `_THROWS_AS`, `_THROWS_WITH`, `_THROWS_MATCHES`, `_NOTHROW` | Exception checks |
| `BLOOMTEST_BEFORE_SUITE` / `BLOOMTEST_AFTER_SUITE` | Suite fixtures |
| `BLOOMTEST_INFO`, `BLOOMTEST_CAPTURE` | Scoped context on failure |
| `BLOOMTEST_WARN`, `BLOOMTEST_MESSAGE`, `BLOOMTEST_FAIL`, `BLOOMTEST_SUCCEED` | Diagnostics |
| `skip(reason)`, `unmet(reason)` | Optional / required prerequisite missing |

Tests run serially. A test may record assertions from worker threads but must join them
before it returns. `tmp_dir()` gives each test a directory that is removed afterwards.

## Running

```sh
./my_tests                     # all tests
./my_tests 'suite/*'           # filter by id glob
./my_tests --list              # list ids
./my_tests -r json -o out.json # console (default), json or junit
```

Exit codes: `0` pass or skip, `1` failure, `2` empty selection, `3` internal error or
timeout, `64` bad command line.

## License

MIT. See [LICENSE](LICENSE).
