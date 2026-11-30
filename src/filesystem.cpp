#include "temp.hpp"

#include <bloomtest/runner.hpp>
#include <bloomtest/support/filesystem.hpp>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace bloom::test::fs {

namespace {

std::string describe(const char* action, const Path& path, const std::error_code& code) {
    std::string text = action;
    text += ' ';
    text += path.string();
    text += ": ";
    text += code.message();
    return text;
}

[[noreturn]] void throw_error(const char* action, const Path& path, const std::error_code& code) {
    throw Error(describe(action, path, code), path, code);
}

[[noreturn]] void throw_errno(const char* action, const Path& path) {
    throw_error(action, path, {errno, std::generic_category()});
}

}

Error::Error(std::string text, Path path, std::error_code code)
    : std::runtime_error(std::move(text)), path_(std::move(path)), code_(code) {}

std::string read(const Path& path) {
    std::error_code code;
    const auto length = std::filesystem::file_size(path, code);
    if (code) {
        throw_error("cannot read", path, code);
    }
    std::string contents;
    contents.resize(static_cast<std::size_t>(length));
    if (length == 0) {
        return contents;
    }
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        throw_errno("cannot read", path);
    }
    const std::size_t got = std::fread(contents.data(), 1, contents.size(), file);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed || got != contents.size()) {
        throw Error("cannot read " + path.string() + ": the file changed while it was read", path, {});
    }
    return contents;
}

void write(const Path& path, std::string_view contents) {
    make_dirs(path.parent_path());
    FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        throw_errno("cannot write", path);
    }
    const std::size_t put = std::fwrite(contents.data(), 1, contents.size(), file);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed || put != contents.size()) {
        throw Error("cannot write " + path.string() + ": wrote " + std::to_string(put) + " of " +
                        std::to_string(contents.size()) + " bytes",
                    path, {});
    }
}

void append(const Path& path, std::string_view contents) {
    make_dirs(path.parent_path());
    FILE* file = std::fopen(path.c_str(), "ab");
    if (file == nullptr) {
        throw_errno("cannot write", path);
    }
    const std::size_t put = std::fwrite(contents.data(), 1, contents.size(), file);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    if (failed || put != contents.size()) {
        throw Error("cannot append to " + path.string(), path, {});
    }
}

bool exists(const Path& path) {
    std::error_code code;
    return std::filesystem::exists(path, code);
}

bool is_file(const Path& path) {
    std::error_code code;
    return std::filesystem::is_regular_file(path, code);
}

bool is_directory(const Path& path) {
    std::error_code code;
    return std::filesystem::is_directory(path, code);
}

std::uintmax_t size(const Path& path) {
    std::error_code code;
    const auto length = std::filesystem::file_size(path, code);
    if (code) {
        throw_error("cannot size", path, code);
    }
    return length;
}

void make_dirs(const Path& path) {
    if (path.empty()) {
        return;
    }
    std::error_code code;
    std::filesystem::create_directories(path, code);
    if (code) {
        throw_error("cannot create", path, code);
    }
}

void remove(const Path& path) {
    std::error_code code;
    std::filesystem::remove_all(path, code);
    if (code) {
        throw_error("cannot remove", path, code);
    }
}

std::vector<Path> list(const Path& path) {
    std::error_code code;
    std::vector<Path> entries;
    for (std::filesystem::directory_iterator it(path, code), end; !code && it != end;
         it.increment(code)) {
        entries.push_back(it->path());
    }
    if (code) {
        throw_error("cannot list", path, code);
    }
    std::sort(entries.begin(), entries.end());
    return entries;
}

void copy(const Path& from, const Path& to) {
    if (bloom::test::fs::exists(to)) {
        throw Error("cannot copy to " + to.string() + ": the destination exists", to, {});
    }
    std::error_code code;
    std::filesystem::copy(from, to, std::filesystem::copy_options::recursive, code);
    if (code) {
        throw_error("cannot copy", from, code);
    }
}

void move(const Path& from, const Path& to) {
    std::error_code code;
    std::filesystem::rename(from, to, code);
    if (!code) {
        return;
    }

    bloom::test::fs::copy(from, to);
    bloom::test::fs::remove(from);
}

}

namespace bloom::test {

namespace {

using fs::Path;

std::mutex temp_mutex;

Path temp_root;
std::atomic<std::uint64_t> temp_counter{0};

struct TmpScope {
    std::optional<Path> directory;
    bool keep = false;
};

TmpScope process_scope;
std::deque<TmpScope> scopes;

bool is_tag_character(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

const Path& root_directory() {
    if (temp_root.empty()) {
        std::error_code code;
        const Path base = std::filesystem::temp_directory_path(code);
        if (code) {
            throw fs::Error("cannot find the temporary directory: " + code.message(), Path("."), code);
        }
        std::string tag;
        for (const char c : executable_path().stem().string()) {
            tag.push_back(is_tag_character(c) ? c : '_');
        }
        if (tag.empty()) {
            tag = "tests";
        }
        tag += "-";
        tag += std::to_string(static_cast<long>(::getpid()));
        temp_root = base / ("bloomtest-" + tag);
    }
    return temp_root;
}

Path new_directory(const std::string& leaf) {
    const Path path = root_directory() / (std::to_string(++temp_counter) + "-" + leaf);
    fs::make_dirs(path);
    return path;
}

std::string owner_of(const TmpScope& scope) {
    static_cast<void>(scope);
    std::string leaf;
    if (const TestInfo* test = current_test()) {
        for (const char c : test->id) {
            leaf.push_back(is_tag_character(c) ? c : '_');
        }
        leaf += '-';
    }
    return leaf + "tmp";
}

struct RootCleanup {

    ~RootCleanup() {
        const std::scoped_lock lock(temp_mutex);
        if (!temp_root.empty()) {
            std::error_code code;
            std::filesystem::remove(temp_root, code);
        }
    }
};

}

const fs::Path& tmp_dir() {
    const std::scoped_lock lock(temp_mutex);
    TmpScope& scope = scopes.empty() ? process_scope : scopes.back();
    if (!scope.directory.has_value()) {
        scope.directory = new_directory(owner_of(scope));
    }
    return *scope.directory;
}

TempDir::TempDir() {
    const std::scoped_lock lock(temp_mutex);
    path_ = new_directory("scratch");
}

TempDir::TempDir(TempDir&& other) noexcept : path_(std::move(other.path_)) {
    other.path_.clear();
}

TempDir& TempDir::operator=(TempDir&& other) noexcept {
    if (this != &other) {
        if (!path_.empty()) {
            std::error_code code;
            std::filesystem::remove_all(path_, code);
        }
        path_ = std::move(other.path_);
        other.path_.clear();
    }
    return *this;
}

TempDir::~TempDir() {
    if (!path_.empty()) {
        std::error_code code;
        std::filesystem::remove_all(path_, code);
    }
}

fs::Path TempDir::release() noexcept {
    fs::Path released = std::move(path_);
    path_.clear();
    return released;
}

namespace detail {

void begin_tmp_scope(bool keep) {
    const std::scoped_lock lock(temp_mutex);
    scopes.push_back(TmpScope{std::nullopt, keep});
}

void end_tmp_scope() {
    const std::scoped_lock lock(temp_mutex);
    if (scopes.empty()) {
        return;
    }
    TmpScope& scope = scopes.back();
    if (scope.directory.has_value() && !scope.keep) {
        std::error_code code;
        std::filesystem::remove_all(*scope.directory, code);
    }
    scopes.pop_back();
}

}

namespace {

const RootCleanup root_cleanup;

}

}
