#include "selftest.hpp"

#include <cerrno>

namespace {

using namespace bloom::test;
using fs::Path;

}

BLOOMTEST("filesystem", "write, read and append whole files") {
    const Path file = tmp_dir() / "nested" / "deeper" / "note.txt";
    BLOOMTEST_CHECK_FALSE(fs::exists(file));
    fs::write(file, "first");
    BLOOMTEST_CHECK(fs::read(file) == "first");
    fs::append(file, " then more\n");
    BLOOMTEST_CHECK(fs::read(file) == "first then more\n");
    fs::write(file, "replaced");
    BLOOMTEST_CHECK(fs::read(file) == "replaced");
    fs::write(file, "");
    BLOOMTEST_CHECK(fs::read(file).empty());
    BLOOMTEST_CHECK(fs::size(file) == 0);
    const std::string binary = std::string("a\0b", 3);
    fs::write(file, binary);
    BLOOMTEST_CHECK(fs::read(file) == binary);
    BLOOMTEST_CHECK(fs::size(file) == 3);
}

BLOOMTEST("filesystem", "a missing file or an unreadable path reports the path and the cause") {
    const Path missing = tmp_dir() / "absent.txt";
    try {
        fs::read(missing);
        BLOOMTEST_FAIL("reading a missing file succeeded");
    } catch (const fs::Error& error) {
        BLOOMTEST_CHECK(error.path() == missing);
        BLOOMTEST_CHECK(text::contains(error.what(), missing.string()));
        BLOOMTEST_CHECK(error.code() != std::error_code{});
        BLOOMTEST_CHECK(error.code().value() == ENOENT);
    }
    const Path directory = tmp_dir() / "a-directory";
    fs::make_dirs(directory);
    BLOOMTEST_CHECK_THROWS_AS(fs::read(directory), fs::Error);
    BLOOMTEST_CHECK(fs::is_directory(directory));
    BLOOMTEST_CHECK_FALSE(fs::is_file(directory));
    BLOOMTEST_CHECK(fs::is_file(tmp_dir() / "absent.txt") == false);
}

BLOOMTEST("filesystem", "listing is sorted and skips the dot entries") {
    const Path directory = tmp_dir() / "listing";
    fs::make_dirs(directory / "sub");
    fs::write(directory / "b.txt", "b");
    fs::write(directory / "a.txt", "a");
    const std::vector<Path> entries = fs::list(directory);
    BLOOMTEST_REQUIRE(entries.size() == 3);
    BLOOMTEST_CHECK(entries[0].filename() == "a.txt");
    BLOOMTEST_CHECK(entries[1].filename() == "b.txt");
    BLOOMTEST_CHECK(entries[2].filename() == "sub");
    BLOOMTEST_CHECK_THROWS_AS(fs::list(tmp_dir() / "never-created"), fs::Error);
}

BLOOMTEST("filesystem", "remove takes a file or a whole tree and tolerates what is absent") {
    const Path tree = tmp_dir() / "tree";
    fs::write(tree / "one" / "two.txt", "x");
    fs::remove(tree / "one" / "two.txt");
    BLOOMTEST_CHECK_FALSE(fs::exists(tree / "one" / "two.txt"));
    fs::remove(tree);
    BLOOMTEST_CHECK_FALSE(fs::exists(tree));
    fs::remove(tmp_dir() / "nothing-here");
}

BLOOMTEST("filesystem", "copy duplicates a tree, move renames it") {
    const Path source = tmp_dir() / "source";
    fs::write(source / "inner" / "file.txt", "data");
    const Path copy_target = tmp_dir() / "copy";
    fs::copy(source, copy_target);
    BLOOMTEST_CHECK(fs::read(copy_target / "inner" / "file.txt") == "data");
    BLOOMTEST_CHECK(fs::read(source / "inner" / "file.txt") == "data");
    BLOOMTEST_CHECK_THROWS_AS(fs::copy(source, copy_target), fs::Error);
    const Path moved = tmp_dir() / "moved";
    fs::move(copy_target, moved);
    BLOOMTEST_CHECK(fs::read(moved / "inner" / "file.txt") == "data");
    BLOOMTEST_CHECK_FALSE(fs::exists(copy_target));
    fs::copy(source / "inner" / "file.txt", tmp_dir() / "single.txt");
    BLOOMTEST_CHECK(fs::read(tmp_dir() / "single.txt") == "data");
}

BLOOMTEST("filesystem", "make_dirs creates ancestors and accepts an existing directory") {
    const Path deep = tmp_dir() / "a" / "b" / "c";
    fs::make_dirs(deep);
    BLOOMTEST_CHECK(fs::is_directory(deep));
    fs::make_dirs(deep);
    fs::make_dirs("");
}

BLOOMTEST("filesystem", "the test's temporary directory is real, private and inside the temp root") {
    const Path& directory = tmp_dir();
    BLOOMTEST_CHECK(fs::is_directory(directory));
    BLOOMTEST_CHECK(&tmp_dir() == &directory);
    BLOOMTEST_CHECK(directory.filename().string().ends_with("-tmp"));
    BLOOMTEST_CHECK(text::contains(directory.string(), "bloomtest-"));
    BLOOMTEST_CHECK(text::contains(directory.string(), executable_path().stem().string()));
    BLOOMTEST_CHECK(directory.is_absolute());
    fs::write(directory / "scratch.txt", "x");
    BLOOMTEST_CHECK(fs::exists(directory / "scratch.txt"));
}

BLOOMTEST("filesystem", "two tests never share a temporary directory") {

    BLOOMTEST_CHECK(fs::list(tmp_dir()).empty());
}

BLOOMTEST("filesystem", "a TempDir lives as long as its object") {
    Path held;
    {
        TempDir temporary;
        held = temporary.path();
        BLOOMTEST_CHECK(fs::is_directory(held));
        fs::write(held / "file.txt", "x");
    }
    BLOOMTEST_CHECK_FALSE(fs::exists(held));
    Path kept;
    {
        TempDir temporary;
        kept = temporary.release();
    }
    BLOOMTEST_CHECK(fs::is_directory(kept));
    fs::remove(kept);
    Path moved_to;
    {
        TempDir first;
        moved_to = first.path();
        TempDir second = std::move(first);
        BLOOMTEST_CHECK(second.path() == moved_to);
        BLOOMTEST_CHECK(fs::is_directory(moved_to));
    }
    BLOOMTEST_CHECK_FALSE(fs::exists(moved_to));
}
