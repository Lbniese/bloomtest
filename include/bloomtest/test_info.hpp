#pragma once

#include <bloomtest/location.hpp>

#include <string>
#include <string_view>

namespace bloom::test {

struct TestInfo {
    std::string suite;
    std::string name;
    std::string id;
    SourceLocation where;
};

inline std::string make_test_id(std::string_view suite, std::string_view name) {
    if (suite.empty()) {
        return std::string(name);
    }
    std::string id;
    id.reserve(suite.size() + name.size() + 1);
    id.append(suite);
    id.push_back('/');
    id.append(name);
    return id;
}

}
