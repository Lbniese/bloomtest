#include <bloomtest/bloomtest.hpp>

#include "inventory.hpp"

#include <limits>
#include <vector>

#ifndef STOCK_TOOL
#error "Build with CMake, which defines the path of the stock_tool executable."
#endif

namespace {

using namespace bloom::test;

inventory::Stock stocked_with(std::initializer_list<std::pair<std::string, int>> units) {
    inventory::Stock stock;
    for (const auto& [sku, quantity] : units) {
        stock.receive(sku, quantity);
    }
    return stock;
}

}

namespace stock_cases {

struct ReleaseCase {
    const char* name;
    int in_stock;
    int requested;
    bool released;
    int left;
};

const ReleaseCase kReleaseCases[] = {
    {"everything", 5, 5, true, 0},
    {"part of it", 5, 3, true, 2},
    {"one more than there is", 5, 6, false, 5},
    {"from an empty unit", 0, 1, false, 0},
};

}

template <>
struct bloom::test::NameOf<stock_cases::ReleaseCase> {
    static std::string name(const stock_cases::ReleaseCase& case_) { return case_.name; }
};

namespace {

using namespace bloom::test;

BLOOMTEST("stock", "counts what was received") {
    const inventory::Stock stock = stocked_with({{"bolt", 12}, {"nut", 30}});
    BLOOMTEST_CHECK(stock.count("bolt") == 12);
    BLOOMTEST_CHECK(stock.count("nut") == 30);
    BLOOMTEST_CHECK(stock.count("washer") == 0);
    BLOOMTEST_CHECK(stock.items() == std::map<std::string, int>{{"bolt", 12}, {"nut", 30}});
}

BLOOMTEST("stock", "releasing takes exactly what was asked") {
    inventory::Stock stock = stocked_with({{"bolt", 10}});
    BLOOMTEST_REQUIRE(stock.release("bolt", 4));
    BLOOMTEST_CHECK(stock.count("bolt") == 6);
    BLOOMTEST_CHECK_FALSE(stock.release("bolt", 7));
    BLOOMTEST_CHECK(stock.count("bolt") == 6);
}

BLOOMTEST("stock", "a quantity that is not positive is refused") {
    inventory::Stock stock;
    BLOOMTEST_CHECK_THROWS_AS(stock.receive("bolt", 0), std::invalid_argument);
    BLOOMTEST_CHECK_THROWS_WITH(stock.receive("bolt", -3), "quantity must be positive, not -3");
    BLOOMTEST_CHECK_THROWS_MATCHES(stock.release("bolt", 0), std::invalid_argument, "must be positive");
    BLOOMTEST_CHECK_NOTHROW(stock.receive("bolt", 1));
    BLOOMTEST_CHECK_THROWS_AS(stocked_with({{"bolt", std::numeric_limits<int>::max()}}).receive("bolt", 1),
                              std::length_error);
}

BLOOMTEST_P("stock", "releasing a quantity", stock_cases::kReleaseCases, const stock_cases::ReleaseCase& case_) {
    inventory::Stock stock;
    if (case_.in_stock > 0) {
        stock.receive("bolt", case_.in_stock);
    }
    BLOOMTEST_INFO("row " << case_.name);
    BLOOMTEST_CHECK(stock.release("bolt", case_.requested) == case_.released);
    BLOOMTEST_CHECK(stock.count("bolt") == case_.left);
}

namespace {
inventory::Stock g_shared;
}

BLOOMTEST_BEFORE_SUITE("ledger") {
    g_shared = stocked_with({{"bolt", 100}, {"nut", 100}});
}

BLOOMTEST_AFTER_SUITE("ledger") {

    BLOOMTEST_REQUIRE(g_shared.items() == std::map<std::string, int>{{"bolt", 100}, {"nut", 100}});
}

BLOOMTEST("ledger", "the shared stock is loaded") {
    BLOOMTEST_CHECK(g_shared.items().size() == 2);
}

BLOOMTEST("ledger", "a copy can be drawn down without touching the shared stock") {
    inventory::Stock copy = g_shared;
    BLOOMTEST_REQUIRE(copy.release("bolt", 1));
    BLOOMTEST_CHECK(copy.count("bolt") == 99);
    BLOOMTEST_CHECK(g_shared.count("bolt") == 100);
}

BLOOMTEST("stock", "reads a stock file named by STOCK_FILE") {
    const auto path = env::get("STOCK_FILE");
    skip_unless(path.has_value(), "STOCK_FILE is not set");
    BLOOMTEST_CHECK(fs::is_file(*path));
}

BLOOMTEST("stock_tool", "reports the count of a known unit as JSON") {
    const fs::Path file = tmp_dir() / "stock.txt";
    fs::write(file, "bolt 12\nnut 30\n");
    const proc::Result result = proc::run({STOCK_TOOL, file.string(), "count", "nut"});
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    const json::Value answer = json::Value::parse(result.out);
    BLOOMTEST_CHECK(answer["sku"] == "nut");
    BLOOMTEST_CHECK(answer["count"] == 30);
}

BLOOMTEST("stock_tool", "exits with 2 for a unit it does not know") {
    const fs::Path file = tmp_dir() / "stock.txt";
    fs::write(file, "bolt 12\n");
    const proc::Result result = proc::run({STOCK_TOOL, file.string(), "count", "washer"});
    BLOOMTEST_CHECK(result.exit_code == 2);
    BLOOMTEST_CHECK(result.succeeded() == false);
    BLOOMTEST_CHECK(json::Value::parse(result.out)["count"] == 0);
}

BLOOMTEST("stock_tool", "a malformed line is reported with its number") {
    const fs::Path file = tmp_dir() / "stock.txt";
    fs::write(file, "bolt 12\nnut\n");
    proc::Options options;
    options.cwd = tmp_dir();
    const proc::Result result = proc::run({STOCK_TOOL, "stock.txt", "count", "bolt"}, options);
    BLOOMTEST_CHECK(result.exit_code == 65);
    BLOOMTEST_CHECK_CONTAINS(result.err, "stock.txt:2: expected");
    BLOOMTEST_CHECK(result.out.empty());
}

BLOOMTEST("stock_tool", "prints usage and exits with 64 without arguments") {
    proc::Options options;
    options.timeout = std::chrono::seconds(10);
    const proc::Result result = proc::run({STOCK_TOOL}, options);
    BLOOMTEST_CHECK(result.exit_code == exit_code::usage);
    BLOOMTEST_CHECK_MATCHES(result.err, "^usage: stock_tool <file> count <sku>");
}

BLOOMTEST("stock", "a missing program is an error, not a failed command") {
    BLOOMTEST_CHECK_THROWS_AS(proc::run({"/no/such/directory/stock_tool"}), proc::Error);
}

BLOOMTEST("stock", "a variable set inside a scope is gone outside it") {
    env::Scope scope;
    scope.set("STOCK_FILE", "probe");
    BLOOMTEST_CHECK(env::get("STOCK_FILE") == std::optional<std::string>("probe"));
    scope.unset("STOCK_FILE");
    BLOOMTEST_CHECK_FALSE(env::has("STOCK_FILE"));
}

}
