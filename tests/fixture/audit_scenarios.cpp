#include <bloomtest/bloomtest.hpp>
#include <csignal>
#include <sys/resource.h>
#include <stdexcept>

BLOOMTEST("audit-crash", "nested") {
    bloom::test::Registry inner;
    inner.add(bloom::test::detail::make_info("inner", "test", bloom::test::SourceLocation::current()), [] {});
    bloom::test::RunOptions options;
    options.handle_signals = false;
    options.reporters.clear();
    static_cast<void>(bloom::test::run(options, inner));
    std::raise(SIGABRT);
}

BLOOMTEST_INIT() {
    if (bloom::test::env::get("BLOOMTEST_FIXTURE_FILE_LIMIT")) {

        const rlimit limit{0, 0};
        if (std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR || setrlimit(RLIMIT_FSIZE, &limit) != 0) {
            throw std::runtime_error("cannot inject reporter file size failure");
        }
    }
}
