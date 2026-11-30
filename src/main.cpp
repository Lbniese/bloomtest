#include "cli.hpp"

#include <bloomtest/runner.hpp>

namespace bloom::test {

int main(int argc, char** argv) {
    return detail::run_command_line(argc, argv);
}

}

int main(int argc, char** argv) {
    return bloom::test::main(argc, argv);
}
