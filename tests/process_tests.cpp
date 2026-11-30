#include "selftest.hpp"

#include <cerrno>
#include <csignal>
#include <optional>

namespace {

using namespace bloom::test;
using namespace std::chrono_literals;

constexpr std::chrono::milliseconds kSoon = 30s;
const std::vector<std::string> kShell = {"/bin/sh", "-c"};

std::vector<std::string> shell(const std::string& script) {
    std::vector<std::string> command = kShell;
    command.push_back(script);
    return command;
}

bool exists(int pid) {
    return ::kill(pid, 0) == 0 || errno != ESRCH;
}

}

BLOOMTEST("process", "a command's output and exit status come back together") {
    const proc::Result result = proc::run(shell("echo out; echo err >&2; exit 3"));
    BLOOMTEST_CHECK(result.out == "out\n");
    BLOOMTEST_CHECK(result.err == "err\n");
    BLOOMTEST_CHECK(result.exit_code == 3);
    BLOOMTEST_CHECK(result.exited());
    BLOOMTEST_CHECK_FALSE(result.signaled());
    BLOOMTEST_CHECK_FALSE(result.succeeded());
    BLOOMTEST_CHECK_FALSE(result.timed_out);
    BLOOMTEST_CHECK(result.status() == "exit 3");

    BLOOMTEST_CHECK(result.command_line() == "/bin/sh -c 'echo out; echo err >&2; exit 3'");
    BLOOMTEST_CHECK(proc::run({"/bin/echo", "a b", "it's"}).command_line() == "/bin/echo 'a b' 'it'\\''s'");
    BLOOMTEST_CHECK(result.command.size() == 3);
    BLOOMTEST_CHECK(result.command.front() == "/bin/sh");
    BLOOMTEST_CHECK(text::contains(result.output(), "stdout:\nout\n"));
    BLOOMTEST_CHECK(text::contains(result.output(), "stderr:\nerr\n"));
    BLOOMTEST_CHECK(result.elapsed >= 0ms);
}

BLOOMTEST("process", "a command that succeeds says so") {
    const proc::Result result = proc::run(shell("printf 'hello\\n'; exit 0"));
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.succeeded());
    BLOOMTEST_CHECK(result.status() == "exit 0");
    BLOOMTEST_CHECK(result.output() == "output:\nhello\n");
}

BLOOMTEST("process", "a command killed by a signal reports the signal") {
    const proc::Result result = proc::run(shell("kill -9 $$"));
    BLOOMTEST_CHECK(result.signaled());
    BLOOMTEST_CHECK(result.signal == SIGKILL);
    BLOOMTEST_CHECK_FALSE(result.exited());
    BLOOMTEST_CHECK_FALSE(result.succeeded());
    BLOOMTEST_CHECK(result.status() == "killed by SIGKILL (signal 9)");
    const proc::Result abort = proc::run(shell("kill -TERM $$"));
    BLOOMTEST_CHECK(abort.signal == SIGTERM);
}

BLOOMTEST("process", "input reaches stdin and comes back through stdout") {
    proc::Options options;
    options.input = "line one\nline two\n";
    const proc::Result result = proc::run({"/bin/cat"}, options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "line one\nline two\n");
}

BLOOMTEST("process", "input larger than a pipe buffer streams both ways") {

    const std::string payload(2u * 1024u * 1024u, 'x');
    proc::Options options;
    options.input = payload;
    options.timeout = kSoon;
    const proc::Result result = proc::run(shell("tr x y"), options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == std::string(payload.size(), 'y'));
}

BLOOMTEST("process", "a child that ignores stdin does not break the writer") {
    proc::Options options;
    options.input = std::string(1024u * 1024u, 'z');
    options.timeout = kSoon;
    const proc::Result result = proc::run(shell("exit 0"), options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
}

BLOOMTEST("process", "stderr can be merged into stdout") {
    proc::Options options;
    options.merge_stderr = true;
    const proc::Result result = proc::run(shell("echo one; echo two >&2"), options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "one\ntwo\n");
    BLOOMTEST_CHECK(result.err.empty());
    BLOOMTEST_CHECK(result.output() == "output:\none\ntwo\n");
}

BLOOMTEST("process", "the working directory can be set for the child") {
    const fs::Path directory = tmp_dir() / "work";
    fs::make_dirs(directory);
    fs::write(directory / "marker.txt", "here");
    proc::Options options;
    options.cwd = directory;
    const proc::Result result = proc::run(shell("ls"), options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "marker.txt\n");
    const proc::Result printed = proc::run({"/bin/pwd", "-P"}, options);
    BLOOMTEST_REQUIRE_SUCCEEDED(printed);
    BLOOMTEST_CHECK(fs::Path(text::trim(printed.out)) == std::filesystem::canonical(directory));
    options.cwd = tmp_dir() / "no-such-directory";
    BLOOMTEST_CHECK_THROWS_AS(proc::run(shell("true"), options), proc::Error);
}

BLOOMTEST("process", "environment overrides reach the child") {
    proc::Options options;
    options.set_env("BLOOMTEST_CHILD_ONLY", "one two");
    options.set_env("BLOOMTEST_CHILD_SECOND", "2");
    options.unset_env("BLOOMTEST_CHILD_REMOVED");
    options.unset_env("BLOOMTEST_CHILD_ABSENT");
    options.set_env("BLOOMTEST_CHILD_TWICE", "a");
    options.set_env("BLOOMTEST_CHILD_TWICE", "b");
    env::Scope restore;
    restore.set("BLOOMTEST_CHILD_REMOVED", "present");
    restore.set("BLOOMTEST_CHILD_INHERITED", "from parent");
    restore.set("BLOOMTEST_CHILD_GONE_1", "1");
    restore.set("BLOOMTEST_CHILD_GONE_2", "2");
    options.unset_env_prefix("BLOOMTEST_CHILD_GONE_");
    const proc::Result result = proc::run(
        shell("echo \"[$BLOOMTEST_CHILD_ONLY][$BLOOMTEST_CHILD_SECOND][${BLOOMTEST_CHILD_REMOVED-unset}]"
              "[$BLOOMTEST_CHILD_INHERITED][${BLOOMTEST_CHILD_ABSENT-unset}][$BLOOMTEST_CHILD_TWICE]\";"
              "echo \"[$BLOOMTEST_CHILD_GONE_1][$BLOOMTEST_CHILD_GONE_2]\""),
        options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "[one two][2][unset][from parent][unset][b]\n[][]\n");
    BLOOMTEST_CHECK(env::get("BLOOMTEST_CHILD_ONLY") == std::nullopt);
    BLOOMTEST_CHECK(env::get("BLOOMTEST_CHILD_REMOVED") == std::optional<std::string>("present"));
}

BLOOMTEST("process", "a cleared environment starts the child from nothing") {
    proc::Options options;
    options.clear_environment();
    options.set_env("BLOOMTEST_CHILD_ONLY", "kept");

    const proc::Result result = proc::run({"/usr/bin/env"}, options);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "BLOOMTEST_CHILD_ONLY=kept\n");
}

BLOOMTEST("process", "a command that runs too long is stopped and reported as a timeout") {
    proc::Options options;
    options.timeout = 200ms;
    const Clock::time_point start = Clock::now();
    const proc::Result result = proc::run(shell("echo started; sleep 30"), options);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    BLOOMTEST_CHECK(result.timed_out);
    BLOOMTEST_CHECK(result.signaled());
    BLOOMTEST_CHECK(result.signal == SIGKILL);
    BLOOMTEST_CHECK(result.out == "started\n");
    BLOOMTEST_CHECK(text::starts_with(result.status(), "timed out after "));
    BLOOMTEST_CHECK(elapsed < 5s);
    BLOOMTEST_CHECK(result.elapsed < 5s);
}

BLOOMTEST("process", "a command that cannot start throws with the command line") {
    try {
        proc::run({"bloomtest-no-such-program-xyz", "--flag"});
        BLOOMTEST_FAIL("starting a missing program succeeded");
    } catch (const proc::Error& error) {
        BLOOMTEST_CHECK(text::contains(error.what(), "cannot start"));
        BLOOMTEST_CHECK(text::contains(error.what(), "bloomtest-no-such-program-xyz --flag"));
    }
    BLOOMTEST_CHECK_THROWS_AS(proc::run({}), proc::Error);
}

BLOOMTEST("process", "output past the limit is an error, not a silent cut") {
    proc::Options options;
    options.max_output = 1000;
    try {
        proc::run(shell("head -c 200000 /dev/zero | tr '\\0' x"), options);
        BLOOMTEST_FAIL("the output limit was not enforced");
    } catch (const proc::Error& error) {
        BLOOMTEST_CHECK(text::contains(error.what(), "more than 1000 bytes"));
    }
    options.max_output = 1000000;
    BLOOMTEST_REQUIRE_SUCCEEDED(proc::run(shell("head -c 200000 /dev/zero | tr '\\0' x"), options));
}

BLOOMTEST("process", "find locates programs on PATH") {
    const auto shell_path = proc::find("sh");
    BLOOMTEST_REQUIRE(shell_path.has_value());
    BLOOMTEST_CHECK(fs::is_file(*shell_path));
    BLOOMTEST_CHECK(shell_path->filename() == "sh");
    BLOOMTEST_CHECK_FALSE(proc::find("bloomtest-no-such-program-xyz").has_value());
    BLOOMTEST_CHECK(proc::find("/bin/sh").has_value());
    BLOOMTEST_CHECK_FALSE(proc::find("/no/such/dir/program").has_value());
}

BLOOMTEST("process", "expecting success fails with the status and the output") {
    const auto captured = selftest::capture([] {
        BLOOMTEST_CHECK_SUCCEEDED(proc::run(shell("echo detail >&2; exit 7")));
    });
    const Assertion& record = captured.result.records.front();
    BLOOMTEST_CHECK(captured.result.status == Status::Failed);
    BLOOMTEST_CHECK(std::string_view(record.macro_name) == "BLOOMTEST_CHECK_SUCCEEDED");
    BLOOMTEST_CHECK(text::contains(record.expression, "proc::run("));
    BLOOMTEST_CHECK(record.expansion == "exit 7");
    BLOOMTEST_CHECK(text::contains(record.message, "/bin/sh -c 'echo detail >&2; exit 7'"));
    BLOOMTEST_CHECK(text::contains(record.message, "detail\n"));
    const auto fatal = selftest::capture([] { BLOOMTEST_REQUIRE_SUCCEEDED(proc::run({"/usr/bin/false"})); });
    BLOOMTEST_CHECK(fatal.escaped == "aborted");
    const auto passed = selftest::capture([] { BLOOMTEST_REQUIRE_SUCCEEDED(proc::run({"/usr/bin/true"})); });
    BLOOMTEST_CHECK(passed.result.status == Status::Passed);
}

BLOOMTEST("process", "a long output shown in a failure is cut to an excerpt") {
    proc::Options options;
    options.max_output = 100000;
    const proc::Result result = proc::run(shell("head -c 30000 /dev/zero | tr '\\0' y; exit 1"), options);
    BLOOMTEST_CHECK(result.output(1000).size() < 1300);
    BLOOMTEST_CHECK(text::contains(result.output(1000), "more bytes)"));
}

BLOOMTEST("process", "a child runs until it is waited for") {
    proc::Child child = proc::Child::spawn(shell("sleep 0.3; echo finished"), {});
    BLOOMTEST_CHECK(child.valid());
    BLOOMTEST_CHECK(child.pid() > 0);
    BLOOMTEST_CHECK(child.running());
    BLOOMTEST_CHECK(child.wait_for_stdout("finished", 5s));
    const proc::Result result = child.wait();
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "finished\n");
    BLOOMTEST_CHECK_FALSE(child.running());
    BLOOMTEST_CHECK(child.stdout_closed());
}

BLOOMTEST("process", "a child reads what is written to its stdin") {
    proc::Child child = proc::Child::spawn(shell("while read line; do echo \"got $line\"; done"), {});
    BLOOMTEST_CHECK_FALSE(child.stdout_closed());
    child.write("first\n");
    BLOOMTEST_CHECK(child.wait_for_stdout("got first", 5s));
    child.write("second\n");
    BLOOMTEST_CHECK(child.wait_for_stdout("got second", 5s));
    child.close_stdin();
    const proc::Result result = child.wait(5s);
    BLOOMTEST_REQUIRE_SUCCEEDED(result);
    BLOOMTEST_CHECK(result.out == "got first\ngot second\n");
    BLOOMTEST_CHECK_THROWS_AS(child.write("late\n"), proc::Error);
}

BLOOMTEST("process", "waiting for text the child never prints ends when its stream closes") {
    proc::Child child = proc::Child::spawn(shell("echo hi"), {});
    BLOOMTEST_CHECK_FALSE(child.wait_for_stdout("never", 5s));
    BLOOMTEST_CHECK(child.stdout_closed());
}

BLOOMTEST("process", "stderr and stdout are kept apart for a child") {
    proc::Child child = proc::Child::spawn(shell("echo out; echo err >&2; sleep 0.2"), {});
    BLOOMTEST_CHECK(child.wait_for_stderr("err", 5s));
    BLOOMTEST_CHECK(child.stderr_text() == "err\n");
    BLOOMTEST_CHECK(child.stdout_text() == "out\n");
    child.wait();
}

BLOOMTEST("process", "a child is killed when its object dies, leaving nothing behind") {
    int pid = 0;
    {
        proc::Child child = proc::Child::spawn(shell("sleep 30"), {});
        pid = child.pid();
        BLOOMTEST_CHECK(child.running());
    }
    BLOOMTEST_CHECK_FALSE(exists(pid));
    BLOOMTEST_CHECK(pid > 0);
}

BLOOMTEST("process", "wait with a deadline kills a child that ignores it") {
    proc::Child child = proc::Child::spawn(shell("echo before; sleep 30"), {});
    const Clock::time_point start = Clock::now();
    const proc::Result result = child.wait(300ms);
    BLOOMTEST_CHECK(result.timed_out);
    BLOOMTEST_CHECK(result.signaled());
    BLOOMTEST_CHECK(result.out == "before\n");
    BLOOMTEST_CHECK(Clock::now() - start < 5s);
}

BLOOMTEST("process", "terminate lets a child exit on its own terms") {
    proc::Child child = proc::Child::spawn(shell("trap 'echo bye; exit 0' TERM; sleep 30 & wait"), {});
    BLOOMTEST_CHECK(child.running());
    sleep_for(300ms);
    child.terminate(5s);
    BLOOMTEST_CHECK_FALSE(child.running());
    BLOOMTEST_CHECK(child.stdout_text() == "bye\n");
}

BLOOMTEST("process", "terminate escalates to kill when the child ignores the request") {
    proc::Child child = proc::Child::spawn(shell("trap '' TERM; sleep 30 & wait"), {});
    sleep_for(300ms);
    const Clock::time_point start = Clock::now();
    child.terminate(300ms);
    BLOOMTEST_CHECK_FALSE(child.running());
    BLOOMTEST_CHECK(Clock::now() - start < 5s);
    BLOOMTEST_CHECK(child.wait().signaled());
}

BLOOMTEST("process", "a child's output past the limit is dropped, and that is visible") {
    proc::Options options;
    options.max_output = 500;
    proc::Child child = proc::Child::spawn(shell("head -c 100000 /dev/zero | tr '\\0' x"), options);
    const proc::Result result = child.wait(10s);
    BLOOMTEST_CHECK(result.output_truncated);
    BLOOMTEST_CHECK(result.out.size() == 500);
    BLOOMTEST_CHECK(child.output_truncated());
}

BLOOMTEST("process", "children started by a child die with it") {

    int pid = 0;
    {
        proc::Child child = proc::Child::spawn(shell("sleep 30 & echo started; wait"), {});
        BLOOMTEST_REQUIRE(child.wait_for_stdout("started", 5s));
        pid = child.pid();
    }
    BLOOMTEST_CHECK_FALSE(exists(pid));
}

BLOOMTEST("process", "a child can be moved and assigned") {
    proc::Child original = proc::Child::spawn(shell("sleep 30"), {});
    const int pid = original.pid();
    proc::Child moved = std::move(original);
    BLOOMTEST_CHECK(moved.pid() == pid);
    BLOOMTEST_CHECK_FALSE(original.valid());
    proc::Child replaced = proc::Child::spawn(shell("sleep 30"), {});
    const int replaced_pid = replaced.pid();
    replaced = std::move(moved);
    BLOOMTEST_CHECK(replaced.pid() == pid);
    BLOOMTEST_CHECK_FALSE(exists(replaced_pid));
    BLOOMTEST_CHECK(replaced.running());
}

BLOOMTEST("process", "a child that was never started refuses everything but destruction") {
    proc::Child empty;
    BLOOMTEST_CHECK_FALSE(empty.valid());
    BLOOMTEST_CHECK_FALSE(empty.running());
    BLOOMTEST_CHECK_THROWS_AS(empty.stdout_text(), proc::Error);
    BLOOMTEST_CHECK_THROWS_AS(empty.wait(), proc::Error);
    empty.kill();
}
