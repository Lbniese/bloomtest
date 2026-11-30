#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bloom::test::env {

std::optional<std::string> get(std::string_view name);
bool has(std::string_view name);

std::vector<std::string> snapshot();

class Scope {
public:
    Scope() = default;
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope();

    Scope& set(std::string_view name, std::string_view value);
    Scope& unset(std::string_view name);

    Scope& unset_with_prefix(std::string_view prefix);

    void restore();

private:
    struct Change {
        std::string name;
        std::optional<std::string> previous;
    };

    std::vector<Change> changes_;
};

}
