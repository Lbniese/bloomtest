#include <bloomtest/support/environment.hpp>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

extern "C" char** environ;

namespace bloom::test::env {

std::optional<std::string> get(std::string_view name) {
    const std::string key(name);
    const char* value = std::getenv(key.c_str());
    if (value == nullptr) {
        return std::nullopt;
    }
    return std::string(value);
}

bool has(std::string_view name) {
    const std::string key(name);
    return std::getenv(key.c_str()) != nullptr;
}

std::vector<std::string> snapshot() {
    std::vector<std::string> entries;
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        entries.emplace_back(*entry);
    }
    std::sort(entries.begin(), entries.end());
    return entries;
}

namespace {

std::optional<std::string> current_or_null(const std::string& name) {
    if (const char* value = std::getenv(name.c_str()); value != nullptr) {
        return std::string(value);
    }
    return std::nullopt;
}

}

Scope::~Scope() {
    restore();
}

Scope& Scope::set(std::string_view name, std::string_view value) {
    const std::string key(name);
    const std::string data(value);
    const auto known =
        std::find_if(changes_.begin(), changes_.end(), [&](const Change& change) { return change.name == key; });
    if (known == changes_.end()) {
        changes_.push_back(Change{key, current_or_null(key)});
    }
    ::setenv(key.c_str(), data.c_str(), 1);
    return *this;
}

Scope& Scope::unset(std::string_view name) {
    const std::string key(name);
    const auto known =
        std::find_if(changes_.begin(), changes_.end(), [&](const Change& change) { return change.name == key; });
    if (known == changes_.end()) {
        changes_.push_back(Change{key, current_or_null(key)});
    }
    ::unsetenv(key.c_str());
    return *this;
}

Scope& Scope::unset_with_prefix(std::string_view prefix) {
    std::vector<std::string> names;
    for (const std::string& entry : snapshot()) {
        const std::size_t equals = entry.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string name = entry.substr(0, equals);
        if (std::string_view(name).substr(0, prefix.size()) == prefix) {
            names.push_back(name);
        }
    }
    for (const std::string& name : names) {
        unset(name);
    }
    return *this;
}

void Scope::restore() {

    for (auto change = changes_.rbegin(); change != changes_.rend(); ++change) {
        if (change->previous.has_value()) {
            ::setenv(change->name.c_str(), change->previous->c_str(), 1);
        } else {
            ::unsetenv(change->name.c_str());
        }
    }
    changes_.clear();
}

}
