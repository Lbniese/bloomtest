#include <bloomtest/support/process.hpp>

#include "recorder.hpp"

#include <bloomtest/support/text.hpp>
#include <bloomtest/support/time.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <optional>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>
#include <sys/wait.h>

extern "C" char** environ;

#if defined(BLOOMTEST_HAVE_SPAWN_CHDIR_NP)
#define BLOOMTEST_SPAWN_CHDIR(actions, path) posix_spawn_file_actions_addchdir_np(actions, path)
#elif defined(BLOOMTEST_HAVE_SPAWN_CHDIR)
#define BLOOMTEST_SPAWN_CHDIR(actions, path) posix_spawn_file_actions_addchdir(actions, path)
#else
#error "BloomTest needs posix_spawn_file_actions_addchdir or posix_spawn_file_actions_addchdir_np"
#endif

namespace bloom::test::proc {

namespace detail {

constexpr std::size_t kChunk = 64u * 1024u;
constexpr std::size_t kExcerpt = 4000;

class Fd {
public:
    Fd() = default;
    explicit Fd(int fd) : fd_(fd) {}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) {
            reset();
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }
    ~Fd() { reset(); }

    int get() const noexcept { return fd_; }
    bool valid() const noexcept { return fd_ >= 0; }
    void reset() noexcept {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

private:
    int fd_ = -1;
};

struct ExitStatus {
    bool exited = false;
    int code = 0;
    int signal = 0;

    static ExitStatus of(int raw) noexcept {
        ExitStatus status;
        if (WIFEXITED(raw)) {
            status.exited = true;
            status.code = WEXITSTATUS(raw);
        } else if (WIFSIGNALED(raw)) {
            status.signal = WTERMSIG(raw);
        }
        return status;
    }
};

struct ChildState {
    std::mutex mutex;
    std::condition_variable changed;
    std::string out;
    std::string err;
    bool out_closed = false;
    bool err_closed = false;
    bool truncated = false;
    std::size_t kept = 0;
    std::size_t limit = 0;
    std::vector<std::string> command;
    Clock::time_point started;
    std::optional<ExitStatus> exit;
    Fd stdin_end;
    std::thread reader;
};

}

namespace {

using detail::ExitStatus;
using detail::Fd;

constexpr std::size_t kChunk = detail::kChunk;

std::string quote(std::string_view part) {
    if (part.find_first_of(" \"'\\") == std::string_view::npos) {
        return std::string(part);
    }
    std::string out = "'";
    for (const char c : part) {
        if (c == '\'') {
            out += "'\\''";
        } else {
            out.push_back(c);
        }
    }
    out += '\'';
    return out;
}

std::string quoted_command(const std::vector<std::string>& args) {
    std::string out;
    for (std::size_t index = 0; index < args.size(); ++index) {
        if (index != 0) {
            out.push_back(' ');
        }
        out += quote(args[index]);
    }
    return out;
}

const char* signal_name(int signal_number) noexcept {
    switch (signal_number) {
        case SIGHUP:
            return "SIGHUP";
        case SIGINT:
            return "SIGINT";
        case SIGQUIT:
            return "SIGQUIT";
        case SIGABRT:
            return "SIGABRT";
        case SIGKILL:
            return "SIGKILL";
        case SIGSEGV:
            return "SIGSEGV";
        case SIGTERM:
            return "SIGTERM";
        case SIGPIPE:
            return "SIGPIPE";
        default:
            return "a signal";
    }
}

void set_non_blocking(int fd) {
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
}

class PipeSignalsBlocked {
public:
    PipeSignalsBlocked() {
        sigset_t set;
        sigemptyset(&set);
        sigaddset(&set, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &set, &previous_);
        was_blocked_ = sigismember(&previous_, SIGPIPE) == 1;
    }

    ~PipeSignalsBlocked() {
        if (!was_blocked_) {

            sigset_t set;
            sigemptyset(&set);
            sigaddset(&set, SIGPIPE);
            sigset_t pending;
            sigpending(&pending);
            int delivered = 0;
            if (sigismember(&pending, SIGPIPE) == 1) {
                sigwait(&set, &delivered);
            }
            pthread_sigmask(SIG_SETMASK, &previous_, nullptr);
        }
    }

    PipeSignalsBlocked(const PipeSignalsBlocked&) = delete;
    PipeSignalsBlocked& operator=(const PipeSignalsBlocked&) = delete;

private:
    sigset_t previous_{};
    bool was_blocked_ = false;
};

std::vector<std::string> child_environment(const Options& options) {
    std::vector<std::string> entries;
    if (!options.clears_environment()) {
        for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
            entries.emplace_back(*entry);
        }
    }
    const auto name_of = [](const std::string& entry) {
        return std::string_view(entry).substr(0, entry.find('='));
    };
    const auto erase_matching = [&](const auto& predicate) {
        entries.erase(std::remove_if(entries.begin(), entries.end(), predicate), entries.end());
    };
    for (const std::string& prefix : options.env_unset_prefixes()) {
        erase_matching([&](const std::string& entry) {
            return name_of(entry).substr(0, prefix.size()) == prefix;
        });
    }
    for (const std::string& name : options.env_unset()) {
        erase_matching([&](const std::string& entry) { return name_of(entry) == name; });
    }
    for (const auto& [name, value] : options.env_overrides()) {
        erase_matching([&](const std::string& entry) { return name_of(entry) == name; });
        entries.push_back(name + "=" + value);
    }
    return entries;
}

struct Spawned {
    int pid = 0;
    Fd stdin_end;
    Fd stdout_end;
    Fd stderr_end;
};

Spawned spawn(const std::vector<std::string>& args, const Options& options) {
    if (args.empty() || args[0].empty()) {
        throw Error("no program to run");
    }
    int in_pipe[2];
    int out_pipe[2];
    int err_pipe[2];
    if (::pipe(in_pipe) != 0 || ::pipe(out_pipe) != 0 || ::pipe(err_pipe) != 0) {
        throw Error(std::string("cannot create a pipe: ") + std::strerror(errno));
    }
    Fd in_read(in_pipe[0]), in_write(in_pipe[1]);
    Fd out_read(out_pipe[0]), out_write(out_pipe[1]);
    Fd err_read(err_pipe[0]), err_write(err_pipe[1]);

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attributes;
    if (int rc = posix_spawn_file_actions_init(&actions); rc != 0) {
        throw Error(std::string("cannot prepare the child: ") + std::strerror(rc));
    }
    if (int rc = posix_spawnattr_init(&attributes); rc != 0) {
        posix_spawn_file_actions_destroy(&actions);
        throw Error(std::string("cannot prepare the child: ") + std::strerror(rc));
    }

    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);

    posix_spawn_file_actions_adddup2(&actions, in_read.get(), STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, out_write.get(), STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, options.merge_stderr ? out_write.get() : err_write.get(),
                                     STDERR_FILENO);
    for (int fd : {in_read.get(), in_write.get(), out_read.get(), out_write.get(), err_read.get(), err_write.get()}) {
        if (fd > STDERR_FILENO) {
            posix_spawn_file_actions_addclose(&actions, fd);
        }
    }
    if (!options.cwd.empty()) {
        if (int rc = BLOOMTEST_SPAWN_CHDIR(&actions, options.cwd.c_str()); rc != 0) {
            posix_spawnattr_destroy(&attributes);
            posix_spawn_file_actions_destroy(&actions);
            throw Error("cannot enter the working directory " + options.cwd.string() + ": " +
                        std::strerror(rc));
        }
    }

    std::vector<std::string> env = child_environment(options);
    std::vector<char*> argv;
    for (const std::string& arg : args) {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);
    std::vector<char*> envp;
    for (std::string& entry : env) {
        envp.push_back(entry.data());
    }
    envp.push_back(nullptr);

    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, args[0].c_str(), &actions, &attributes, argv.data(), envp.data());
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) {
        throw Error("cannot start " + quoted_command(args) + ": " + std::strerror(rc));
    }

    for (int fd : {in_write.get(), out_read.get(), err_read.get()}) {
        set_non_blocking(fd);
    }
    Spawned child;
    child.pid = pid;
    child.stdin_end = std::move(in_write);
    child.stdout_end = std::move(out_read);
    if (!options.merge_stderr) {
        child.stderr_end = std::move(err_read);
    }
    return child;
}

std::optional<ExitStatus> reap(int pid, Clock::time_point deadline) {
    for (;;) {
        int raw = 0;
        const pid_t done = ::waitpid(pid, &raw, WNOHANG);
        if (done == pid) {
            return ExitStatus::of(raw);
        }
        if (done < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw Error(std::string("cannot wait for the child: ") + std::strerror(errno));
        }
        if (Clock::now() >= deadline) {
            return std::nullopt;
        }
        sleep_for(std::chrono::milliseconds(2));
    }
}

ExitStatus reap_dead(int pid) {
    int raw = 0;
    while (::waitpid(pid, &raw, 0) < 0) {
        if (errno != EINTR) {
            throw Error(std::string("cannot wait for the child: ") + std::strerror(errno));
        }
    }
    return ExitStatus::of(raw);
}

void kill_group(int pid, int signal_number) {
    if (::kill(-pid, signal_number) != 0) {
        ::kill(pid, signal_number);
    }
}

void fill(Result& result, const ExitStatus& status, Clock::time_point start) {
    if (status.exited) {
        result.exit_code = status.code;
    } else {
        result.signal = status.signal;
    }
    result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
}

bool take(Fd& end, std::string& into, std::size_t& kept, std::size_t limit) {
    char buffer[kChunk];
    for (;;) {
        const ssize_t got = ::read(end.get(), buffer, sizeof buffer);
        if (got > 0) {
            kept += static_cast<std::size_t>(got);
            if (kept > limit) {
                return false;
            }
            into.append(buffer, static_cast<std::size_t>(got));
            continue;
        }
        if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            end.reset();
        }
        return true;
    }
}

}

Options& Options::set_env(std::string_view name, std::string_view value) {
    env_.emplace_back(name, value);
    return *this;
}

Options& Options::unset_env(std::string_view name) {
    unset_.emplace_back(name);
    return *this;
}

Options& Options::unset_env_prefix(std::string_view prefix) {
    unset_prefixes_.emplace_back(prefix);
    return *this;
}

Options& Options::clear_environment() {
    clear_ = true;
    return *this;
}

std::string Result::command_line() const {
    return quoted_command(command);
}

std::string Result::status() const {
    if (timed_out) {
        return "timed out after " + std::to_string(elapsed.count()) + " ms";
    }
    if (signaled()) {
        return std::string("killed by ") + signal_name(signal) + " (signal " + std::to_string(signal) + ")";
    }
    return "exit " + std::to_string(exit_code);
}

std::string Result::output(std::size_t limit) const {
    std::string text;
    const auto section = [&](const char* label, const std::string& body) {
        if (body.empty()) {
            return;
        }
        text += label;
        text += ":\n";
        if (body.size() > limit) {
            text += body.substr(0, limit);
            text += "\n... (" + std::to_string(body.size() - limit) + " more bytes)\n";
        } else {
            text += body;
            if (body.back() != '\n') {
                text.push_back('\n');
            }
        }
    };
    if (err.empty()) {
        section("output", out);
    } else {
        section("stdout", out);
        section("stderr", err);
    }
    return text;
}

void expect_success(const Result& result, const char* expression, const char* macro_name,
                    const SourceLocation& where, bloom::test::detail::Fatality fatality) {
    Assertion record;
    record.outcome = result.succeeded() ? Outcome::Passed : Outcome::Failed;
    record.macro_name = macro_name;
    record.expression = expression;
    record.where = where;
    if (!result.succeeded()) {
        record.expansion = result.status();
        record.message = quoted_command(result.command) + "\n" + result.output(detail::kExcerpt);
    }
    bloom::test::detail::recorder().record(std::move(record), fatality);
}

Result run(const std::vector<std::string>& args, const Options& options) {
    const Clock::time_point start = Clock::now();
    Spawned child = spawn(args, options);
    Result result;
    result.command = args;

    const bool bounded = options.timeout.has_value();
    const Clock::time_point forever = Clock::time_point::max();
    const Clock::time_point deadline = bounded ? start + *options.timeout : forever;
    bool timed_out = false;
    Clock::time_point drain_deadline = forever;
    std::size_t input_written = 0;
    std::size_t kept = 0;
    const auto give_up = [&](std::string what) -> Error {
        kill_group(child.pid, SIGKILL);
        reap_dead(child.pid);
        return Error(std::move(what));
    };
    {
        const PipeSignalsBlocked block_pipe;
        for (;;) {
            if (!timed_out && Clock::now() >= deadline) {

                timed_out = true;
                kill_group(child.pid, SIGKILL);
                drain_deadline = Clock::now() + std::chrono::seconds(1);
            }
            struct pollfd fds[3];
            int count = 0;
            const bool feeding = input_written < options.input.size();
            if (feeding) {
                fds[count++] = pollfd{child.stdin_end.get(), POLLOUT, 0};
            }
            const bool reading_out = child.stdout_end.valid();
            const bool reading_err = child.stderr_end.valid();
            if (reading_out) {
                fds[count++] = pollfd{child.stdout_end.get(), POLLIN, 0};
            }
            if (reading_err) {
                fds[count++] = pollfd{child.stderr_end.get(), POLLIN, 0};
            }
            if (count == 0) {
                break;
            }
            int wait_ms = -1;
            const Clock::time_point limit = timed_out ? drain_deadline : deadline;
            if (limit != forever) {
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(limit - Clock::now());
                if (remaining <= std::chrono::milliseconds::zero()) {
                    if (timed_out) {
                        break;
                    }
                    continue;
                }
                wait_ms = static_cast<int>(std::max<long long>(1, remaining.count()));
            }
            const int ready = ::poll(fds, static_cast<nfds_t>(count), wait_ms);
            if (ready < 0) {
                if (errno == EINTR) {
                    continue;
                }
                throw give_up(std::string("cannot talk to the child: ") + std::strerror(errno));
            }
            int index = 0;
            if (feeding) {
                const short events = fds[index++].revents;
                if ((events & (POLLOUT | POLLERR | POLLHUP)) != 0) {
                    const std::size_t left = options.input.size() - input_written;
                    const ssize_t put = ::write(child.stdin_end.get(), options.input.data() + input_written,
                                                std::min(left, kChunk));
                    if (put > 0) {
                        input_written += static_cast<std::size_t>(put);
                    } else if (put < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {

                        input_written = options.input.size();
                    }
                    if (input_written == options.input.size()) {
                        child.stdin_end.reset();
                    }
                }
            }
            if (reading_out) {
                if (!take(child.stdout_end, result.out, kept, options.max_output)) {
                    throw give_up(quoted_command(args) + " produced more than " +
                                  std::to_string(options.max_output) + " bytes of output");
                }
            }
            if (reading_err) {
                if (!take(child.stderr_end, result.err, kept, options.max_output)) {
                    throw give_up(quoted_command(args) + " produced more than " +
                                  std::to_string(options.max_output) + " bytes of output");
                }
            }
        }
    }
    child.stdin_end.reset();

    std::optional<ExitStatus> status =
        reap(child.pid, bounded ? deadline + std::chrono::seconds(1) : forever);
    if (!status.has_value()) {
        timed_out = true;
        kill_group(child.pid, SIGKILL);
        status = reap_dead(child.pid);
    }
    fill(result, *status, start);
    result.timed_out = timed_out;
    return result;
}

std::optional<std::filesystem::path> find(std::string_view program) {
    std::error_code code;
    if (program.find('/') != std::string_view::npos) {
        const std::filesystem::path direct(program);
        if (std::filesystem::is_regular_file(direct, code) && ::access(direct.c_str(), X_OK) == 0) {
            return direct;
        }
        return std::nullopt;
    }
    const char* path = ::getenv("PATH");
    if (path == nullptr) {
        return std::nullopt;
    }

    for (const std::string& entry : text::split(path, ':')) {
        const std::filesystem::path directory = entry.empty() ? std::filesystem::path(".") : std::filesystem::path(entry);
        const std::filesystem::path candidate = directory / std::filesystem::path(program);
        if (std::filesystem::is_regular_file(candidate, code) && ::access(candidate.c_str(), X_OK) == 0) {
            return candidate;
        }
    }
    return std::nullopt;
}

namespace {

void drain(const std::shared_ptr<detail::ChildState>& state, Fd out_end, Fd err_end) {
    const auto take = [&](Fd& end, std::string& into, bool& closed) {
        char buffer[kChunk];
        for (;;) {
            const ssize_t got = ::read(end.get(), buffer, sizeof buffer);
            if (got > 0) {
                const std::scoped_lock lock(state->mutex);

                const std::size_t room = state->kept < state->limit ? state->limit - state->kept : 0;
                const std::size_t keep = std::min(room, static_cast<std::size_t>(got));
                into.append(buffer, keep);
                state->kept += keep;
                if (keep < static_cast<std::size_t>(got)) {
                    state->truncated = true;
                }
                continue;
            }
            if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                end.reset();
                const std::scoped_lock lock(state->mutex);
                closed = true;
            }
            return;
        }
    };
    for (;;) {
        struct pollfd fds[2];
        int count = 0;
        const bool reading_out = out_end.valid();
        const bool reading_err = err_end.valid();
        if (reading_out) {
            fds[count++] = pollfd{out_end.get(), POLLIN, 0};
        }
        if (reading_err) {
            fds[count++] = pollfd{err_end.get(), POLLIN, 0};
        }
        if (count == 0) {
            return;
        }
        if (::poll(fds, static_cast<nfds_t>(count), -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        int index = 0;
        if (reading_out && (fds[index++].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            take(out_end, state->out, state->out_closed);
        }
        if (reading_err && (fds[index++].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            take(err_end, state->err, state->err_closed);
        }
        state->changed.notify_all();
    }
}

}

Child Child::spawn(const std::vector<std::string>& args, const Options& options) {
    Spawned process = proc::spawn(args, options);
    auto state = std::make_shared<detail::ChildState>();
    state->limit = options.max_output;
    state->command = args;
    state->started = Clock::now();
    state->stdin_end = std::move(process.stdin_end);
    Child child;
    child.pid_ = process.pid;
    child.state_ = state;
    std::thread reader([state, out_end = std::move(process.stdout_end),
                        err_end = std::move(process.stderr_end)]() mutable {
        drain(state, std::move(out_end), std::move(err_end));
    });
    state->reader = std::move(reader);
    return child;
}

Child::Child(Child&& other) noexcept : state_(std::move(other.state_)), pid_(other.pid_) {
    other.pid_ = 0;
}

Child& Child::operator=(Child&& other) noexcept {
    if (this != &other) {
        kill();
        state_ = std::move(other.state_);
        pid_ = other.pid_;
        other.pid_ = 0;
    }
    return *this;
}

Child::~Child() {
    kill();
}

namespace {

detail::ChildState& live(const std::shared_ptr<detail::ChildState>& state, int pid) {
    if (pid <= 0 || state == nullptr) {
        throw Error("the child was never started");
    }
    return *state;
}

}

std::string Child::stdout_text() const {
    const std::scoped_lock lock(live(state_, pid_).mutex);
    return state_->out;
}

std::string Child::stderr_text() const {
    const std::scoped_lock lock(live(state_, pid_).mutex);
    return state_->err;
}

bool Child::output_truncated() const {
    const std::scoped_lock lock(live(state_, pid_).mutex);
    return state_->truncated;
}

bool Child::stdout_closed() const {
    const std::scoped_lock lock(live(state_, pid_).mutex);
    return state_->out_closed;
}

bool Child::stderr_closed() const {
    const std::scoped_lock lock(live(state_, pid_).mutex);
    return state_->err_closed;
}

bool Child::wait_for_stdout(std::string_view part, std::chrono::milliseconds timeout) {
    live(state_, pid_);
    std::unique_lock lock(state_->mutex);
    const auto found = [&] { return state_->out.find(part) != std::string::npos; };
    state_->changed.wait_for(lock, timeout, [&] { return found() || state_->out_closed; });
    return found();
}

bool Child::wait_for_stderr(std::string_view part, std::chrono::milliseconds timeout) {
    live(state_, pid_);
    std::unique_lock lock(state_->mutex);
    const auto found = [&] { return state_->err.find(part) != std::string::npos; };
    state_->changed.wait_for(lock, timeout, [&] { return found() || state_->err_closed; });
    return found();
}

void Child::write(std::string_view data) {
    live(state_, pid_);
    const PipeSignalsBlocked block_pipe;
    std::size_t written = 0;
    while (written < data.size()) {
        const int fd = state_->stdin_end.get();
        if (fd < 0) {
            throw Error("stdin of " + quoted_command(state_->command) + " is closed");
        }
        struct pollfd ready{fd, POLLOUT, 0};
        if (::poll(&ready, 1, 5000) <= 0 || (ready.revents & (POLLERR | POLLHUP)) != 0) {
            throw Error("the child does not read its stdin: " + quoted_command(state_->command));
        }
        const ssize_t put = ::write(fd, data.data() + written, std::min(data.size() - written, kChunk));
        if (put > 0) {
            written += static_cast<std::size_t>(put);
        } else if (put < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            throw Error("the child closed its stdin: " + quoted_command(state_->command));
        }
    }
}

void Child::close_stdin() {
    live(state_, pid_);
    const std::scoped_lock lock(state_->mutex);
    state_->stdin_end.reset();
}

bool Child::collect() {

    if (state_->exit.has_value()) {
        return true;
    }
    int raw = 0;
    if (::waitpid(pid_, &raw, WNOHANG) != pid_) {
        return false;
    }
    state_->exit = ExitStatus::of(raw);
    state_->stdin_end.reset();
    return true;
}

bool Child::running() {
    if (pid_ <= 0) {
        return false;
    }
    const std::scoped_lock lock(state_->mutex);
    return !collect();
}

void Child::finish() {
    kill_group(pid_, SIGKILL);
    {
        const std::scoped_lock lock(state_->mutex);
        if (!state_->exit.has_value()) {
            int raw = 0;
            while (::waitpid(pid_, &raw, 0) < 0) {
                if (errno != EINTR) {
                    throw Error(std::string("cannot wait for the child: ") + std::strerror(errno));
                }
            }
            state_->exit = ExitStatus::of(raw);
        }
        state_->stdin_end.reset();
    }
    if (state_->reader.joinable()) {
        state_->reader.join();
    }
}

void Child::kill() {
    if (pid_ > 0) {
        finish();
    }
}

void Child::terminate(std::chrono::milliseconds grace) {
    if (!running()) {
        kill();
        return;
    }
    kill_group(pid_, SIGTERM);
    const Clock::time_point deadline = Clock::now() + grace;
    bool exited = false;
    for (;;) {
        {
            const std::scoped_lock lock(state_->mutex);
            exited = collect();
        }
        if (exited || Clock::now() >= deadline) {
            break;
        }
        sleep_for(std::chrono::milliseconds(2));
    }
    kill();
}

Result Child::wait(std::optional<std::chrono::milliseconds> timeout) {
    live(state_, pid_);
    const Clock::time_point deadline = timeout.has_value() ? Clock::now() + *timeout : Clock::time_point::max();
    bool timed_out = false;
    while (running()) {
        if (Clock::now() >= deadline) {
            timed_out = true;
            break;
        }
        sleep_for(std::chrono::milliseconds(2));
    }
    Result result;
    result.command = state_->command;

    kill();
    result.out = stdout_text();
    result.err = stderr_text();
    result.output_truncated = output_truncated();
    fill(result, *state_->exit, state_->started);
    result.timed_out = timed_out;
    return result;
}

}
