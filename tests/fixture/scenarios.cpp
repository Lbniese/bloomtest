#include <bloomtest/bloomtest.hpp>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unistd.h>

using namespace bloom::test;

namespace {

bool switched_on(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' && value[0] != '0';
}

int g_prepared_state = 0;

}

BLOOMTEST("pass", "checks hold") {
    BLOOMTEST_CHECK(2 + 2 == 4);
    BLOOMTEST_REQUIRE(std::string("ab") + "cd" == "abcd");
    BLOOMTEST_CHECK_THROWS_AS(throw std::runtime_error("expected"), std::runtime_error);
}

BLOOMTEST("pass", "without assertions") {}

const int kParameterValues[] = {1, 2, 3};

BLOOMTEST_P("pass", "parameterized", kParameterValues, const int& value) {
    BLOOMTEST_REQUIRE(value > 0);
    BLOOMTEST_REQUIRE(value < 4);
}

BLOOMTEST("fail", "check continues") {
    BLOOMTEST_CHECK(1 == 2);
    BLOOMTEST_CHECK(std::string("actual") == "expected");
    BLOOMTEST_INFO("with context");
    BLOOMTEST_CHECK(false);
}

BLOOMTEST("fail", "require stops") {
    BLOOMTEST_REQUIRE(2 * 2 == 5);
    BLOOMTEST_CHECK(false);
}

BLOOMTEST("fail", "uncaught exception") {
    throw std::logic_error("escaped the test");
}

BLOOMTEST("fail", "check on another thread") {
    std::thread worker([] { BLOOMTEST_CHECK(1 == 2); });
    worker.join();
}

BLOOMTEST("skip", "optional prerequisite") {
    skip("no sample archive on this machine");
}

BLOOMTEST("skip", "explicit macro") {
    BLOOMTEST_CHECK(true);
    BLOOMTEST_SKIP("needs build " << 42);
}

BLOOMTEST("unmet", "required prerequisite") {
    unmet("no toolchain on PATH");
}

BLOOMTEST("crash", "segfault") {
    std::raise(SIGSEGV);
}

BLOOMTEST("crash", "abort") {
    std::abort();
}

BLOOMTEST("hang", "never returns") {
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

BLOOMTEST("talk", "warns") {
    BLOOMTEST_WARN("something looks off");
}

BLOOMTEST("talk", "message") {
    BLOOMTEST_MESSAGE("detail " << 7);
}

BLOOMTEST("talk", "fails after a message") {
    BLOOMTEST_MESSAGE("explains what follows");
    BLOOMTEST_CHECK(false);
}

BLOOMTEST("tmp", "prints its temporary directory") {
    const std::string directory = tmp_dir().string();
    fs::write(tmp_dir() / "leftover.txt", "x");
    BLOOMTEST_MESSAGE("tmpdir=" << directory);
}

BLOOMTEST("exit", "exits the process") {
    std::exit(9);
}

namespace {

int g_hook_events = 0;

}

BLOOMTEST("hooks", "first") { ++g_hook_events; }
BLOOMTEST("hooks", "second") { ++g_hook_events; }

BLOOMTEST_BEFORE_SUITE("hooks") {
    ++g_hook_events;
}

BLOOMTEST_AFTER_SUITE("hooks") {
    if (g_hook_events != 3) {
        BLOOMTEST_FAIL("hook events: " << g_hook_events);
    }
}

BLOOMTEST("prepared", "runs after setup") {
    BLOOMTEST_REQUIRE(g_prepared_state == 1);
}

BLOOMTEST_BEFORE_SUITE("prepared") {
    g_prepared_state = 1;
}

BLOOMTEST("unprepared", "a") {}
BLOOMTEST("unprepared", "b") {}

BLOOMTEST_BEFORE_SUITE("unprepared") { BLOOMTEST_REQUIRE(false); }

BLOOMTEST_BEFORE_SUITE("skipped-suite") { skip("suite needs a device"); }

BLOOMTEST("skipped-suite", "only") {}

BLOOMTEST_INIT() {
    if (switched_on("BLOOMTEST_FIXTURE_DUPLICATE")) {
        for (const char* name : {"dup", "dup"}) {
            TestInfo info;
            info.suite = "fixture";
            info.name = name;
            info.id = make_test_id("fixture", name);
            Registry::global().add(info, [] {});
        }
    }
    if (switched_on("BLOOMTEST_FIXTURE_INIT_FAIL")) {
        throw std::runtime_error("cannot generate tests");
    }
}
