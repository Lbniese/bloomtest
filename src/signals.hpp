#pragma once

#include <bloomtest/test_info.hpp>

namespace bloom::test::detail {

bool install_crash_handlers();

void set_crash_context(const TestInfo* info);

}
