#pragma once

#include <filesystem>

namespace bloom::test::detail {

void begin_tmp_scope(bool keep);

void end_tmp_scope();

}
