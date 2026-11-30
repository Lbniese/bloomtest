#pragma once

#include <bloomtest/bloomtest.hpp>

#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace selftest {

using namespace bloom::test;

struct Captured {
    TestInfo info;
    TestResult result;
    std::string escaped;
};

template <class Body>
Captured capture(Body body) {
    Captured captured;
    captured.info.suite = "capture";
    captured.info.name = "body";
    captured.info.id = "capture/body";
    Registry registry;
    registry.add(captured.info, [&] {
        try {
            body();
        } catch (const TestAborted&) {
            captured.escaped = "aborted";
            throw;
        } catch (const TestSkipped& signal) {
            captured.escaped = "skipped: " + signal.reason;
            throw;
        } catch (const TestUnmet& signal) {
            captured.escaped = "unmet: " + signal.reason;
            throw;
        }
    });
    RunOptions options;
    options.handle_signals = false;
    std::ostringstream sink;
    options.sink = &sink;
    captured.result = run(options, registry).results.front();
    captured.result.info = &captured.info;
    return captured;
}

struct Scratch {
    Registry registry;
    std::vector<TestInfo> infos;

    void add(std::string_view suite, std::string_view name, std::function<void()> body) {
        TestInfo info;
        info.suite = std::string(suite);
        info.name = std::string(name);
        info.id = make_test_id(suite, name);
        info.where = SourceLocation::current();
        infos.push_back(std::move(info));
        registry.add(infos.back(), std::move(body));
    }
};

struct Ran {
    RunResult run;
    std::string console;
    std::string json;
    std::string junit;
};

template <class Configure>
Ran run_scratch(Scratch& scratch, Configure configure) {
    Ran ran;
    std::ostringstream console, json, junit;
    RunOptions options;
    options.handle_signals = false;
    options.sink = &console;
    options.reporters = {ReporterSpec{Format::Console, {}}, ReporterSpec{Format::Json, {}},
                         ReporterSpec{Format::Junit, {}}};
    configure(options);
    std::vector<std::unique_ptr<Reporter>> reporters;
    reporters.push_back(make_reporter(Format::Console, console, options.reporter));
    reporters.push_back(make_reporter(Format::Json, json, options.reporter));
    reporters.push_back(make_reporter(Format::Junit, junit, options.reporter));
    ran.run = run(options, scratch.registry, reporters);
    ran.console = console.str();
    ran.json = json.str();
    ran.junit = junit.str();
    return ran;
}

inline std::vector<std::string> ids_of(const Ran& ran) {
    std::vector<std::string> ids;
    for (const TestResult& result : ran.run.results) {
        ids.push_back(result.info->id);
    }
    return ids;
}

}
