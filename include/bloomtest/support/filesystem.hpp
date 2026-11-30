#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <string_view>
#include <vector>

namespace bloom::test::fs {

using Path = std::filesystem::path;

class Error : public std::runtime_error {
public:
    Error(std::string message, Path path, std::error_code code);

    const Path& path() const noexcept { return path_; }
    const std::error_code& code() const noexcept { return code_; }

private:
    Path path_;
    std::error_code code_;
};

std::string read(const Path& path);

void write(const Path& path, std::string_view contents);
void append(const Path& path, std::string_view contents);

bool exists(const Path& path);
bool is_file(const Path& path);
bool is_directory(const Path& path);

std::uintmax_t size(const Path& path);

void make_dirs(const Path& path);

void remove(const Path& path);

std::vector<Path> list(const Path& path);

void copy(const Path& from, const Path& to);

void move(const Path& from, const Path& to);

}

namespace bloom::test {

const fs::Path& tmp_dir();

class TempDir {
public:
    TempDir();
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&& other) noexcept;
    TempDir& operator=(TempDir&&) noexcept;
    ~TempDir();

    const fs::Path& path() const noexcept { return path_; }

    fs::Path release() noexcept;

private:
    fs::Path path_;
};

}
