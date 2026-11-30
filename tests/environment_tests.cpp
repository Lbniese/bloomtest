#include "selftest.hpp"

#include <algorithm>
#include <cstdlib>

namespace {

using namespace bloom::test;

constexpr std::string_view kName = "BLOOMTEST_SELFTEST_PROBE";
constexpr std::string_view kOther = "BLOOMTEST_SELFTEST_OTHER";

}

BLOOMTEST("environment", "get and has see the process environment") {
    env::Scope restore;
    restore.unset(kName);
    BLOOMTEST_CHECK_FALSE(env::has(kName));
    BLOOMTEST_CHECK_FALSE(env::get(kName).has_value());
    ::setenv(std::string(kName).c_str(), "value with spaces", 1);
    BLOOMTEST_CHECK(env::has(kName));
    BLOOMTEST_REQUIRE(env::get(kName).has_value());
    BLOOMTEST_CHECK(*env::get(kName) == "value with spaces");
}

BLOOMTEST("environment", "a scope restores set, unset and absent variables") {
    env::Scope outer;
    outer.set(kName, "original");
    {
        env::Scope inner;
        inner.set(kName, "changed");
        inner.unset(kName);
        inner.set(kName, "changed again");
        inner.set(kOther, "added");
        inner.unset("BLOOMTEST_SELFTEST_NEVER_SET");
        BLOOMTEST_CHECK(env::get(kName) == std::optional<std::string>("changed again"));
        BLOOMTEST_CHECK(env::has(kOther));
        inner.restore();
        BLOOMTEST_CHECK(env::get(kName) == std::optional<std::string>("original"));
        BLOOMTEST_CHECK_FALSE(env::has(kOther));

        inner.set(kOther, "second life");
        BLOOMTEST_CHECK(env::get(kOther) == std::optional<std::string>("second life"));
    }
    BLOOMTEST_CHECK(env::get(kName) == std::optional<std::string>("original"));
    BLOOMTEST_CHECK_FALSE(env::has(kOther));
    BLOOMTEST_CHECK_FALSE(env::has("BLOOMTEST_SELFTEST_NEVER_SET"));
}

BLOOMTEST("environment", "unset_with_prefix removes exactly the prefixed names") {
    env::Scope restore;
    restore.set("BLOOMTEST_SELFTEST_PREFIX_A", "1");
    restore.set("BLOOMTEST_SELFTEST_PREFIX_B", "2");
    restore.set("BLOOMTEST_SELFTEST_PREFIXED", "3");
    restore.set("BLOOMTEST_SELFTEST_KEEP", "4");
    {
        env::Scope scope;
        scope.unset_with_prefix("BLOOMTEST_SELFTEST_PREFIX_");
        BLOOMTEST_CHECK_FALSE(env::has("BLOOMTEST_SELFTEST_PREFIX_A"));
        BLOOMTEST_CHECK_FALSE(env::has("BLOOMTEST_SELFTEST_PREFIX_B"));
        BLOOMTEST_CHECK(env::has("BLOOMTEST_SELFTEST_PREFIXED"));
        BLOOMTEST_CHECK(env::has("BLOOMTEST_SELFTEST_KEEP"));
        BLOOMTEST_CHECK(env::get("BLOOMTEST_SELFTEST_PREFIXED") == std::optional<std::string>("3"));
    }
    BLOOMTEST_CHECK(env::has("BLOOMTEST_SELFTEST_PREFIX_A"));
    BLOOMTEST_CHECK(env::has("BLOOMTEST_SELFTEST_PREFIX_B"));
}

BLOOMTEST("environment", "snapshot lists every variable sorted") {
    env::Scope restore;
    restore.set("BLOOMTEST_SELFTEST_SNAP_Z", "26");
    restore.set("BLOOMTEST_SELFTEST_SNAP_A", "1");
    const std::vector<std::string> entries = env::snapshot();
    BLOOMTEST_REQUIRE_FALSE(entries.empty());
    BLOOMTEST_CHECK(std::is_sorted(entries.begin(), entries.end()));
    const auto find = [&](std::string_view name) {
        return std::find_if(entries.begin(), entries.end(), [&](const std::string& entry) {
            return text::starts_with(entry, std::string(name) + "=");
        });
    };
    BLOOMTEST_CHECK(find("BLOOMTEST_SELFTEST_SNAP_A") != entries.end());
    BLOOMTEST_CHECK(find("BLOOMTEST_SELFTEST_SNAP_Z") != entries.end());
    BLOOMTEST_CHECK(find("BLOOMTEST_SELFTEST_SNAP_A") < find("BLOOMTEST_SELFTEST_SNAP_Z"));
    BLOOMTEST_CHECK(*find("BLOOMTEST_SELFTEST_SNAP_A") == "BLOOMTEST_SELFTEST_SNAP_A=1");
    for (const std::string& entry : entries) {
        BLOOMTEST_INFO("entry " << entry);
        BLOOMTEST_CHECK(text::contains(entry, "="));
    }
}

BLOOMTEST("environment", "a scope changes what the C library sees for the test itself") {
    const char* before = ::getenv("BLOOMTEST_SELFTEST_C_LEVEL");
    BLOOMTEST_CHECK(before == nullptr);
    env::Scope scope;
    scope.set("BLOOMTEST_SELFTEST_C_LEVEL", "visible");
    BLOOMTEST_CHECK(std::string(::getenv("BLOOMTEST_SELFTEST_C_LEVEL")) == "visible");
}
