#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace bloom::test::text {

bool contains(std::string_view text, std::string_view part) noexcept;
bool starts_with(std::string_view text, std::string_view prefix) noexcept;
bool ends_with(std::string_view text, std::string_view suffix) noexcept;

std::string_view trim(std::string_view text) noexcept;

std::vector<std::string> split(std::string_view text, char separator);
std::vector<std::string> split(std::string_view text, std::string_view separator);

std::vector<std::string> lines(std::string_view text);

std::string join(const std::vector<std::string>& parts, std::string_view separator);
std::string lower(std::string_view text);
std::string upper(std::string_view text);

std::string replace_all(std::string_view text, std::string_view from, std::string_view to);

bool glob(std::string_view pattern, std::string_view text) noexcept;

class Regex {
public:
    enum class Flag : unsigned {
        none = 0,
        icase = 1,
        multiline = 2,
        dotall = 4,
    };

    explicit Regex(std::string_view pattern, unsigned flags = 0);
    Regex(const Regex&) = delete;
    Regex& operator=(const Regex&) = delete;
    Regex(Regex&&) noexcept;
    Regex& operator=(Regex&&) noexcept;
    ~Regex();

    bool search(std::string_view text) const;

    bool matches(std::string_view text) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::string to_hex(std::string_view bytes, std::string_view separator = {});

std::string from_hex(std::string_view hex);

}
