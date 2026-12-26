#include "FileOps.h"

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

#define CHECK(test) do { if (!(test)) throw std::runtime_error(#test); } while (false)

static dsa::Target snapshot(const fs::path& path) {
    struct stat st{};
    CHECK(lstat(path.c_str(), &st) == 0);
    return {path.string(), st.st_dev, st.st_ino};
}

static void exercise(const fs::path& root) {
    CHECK(setenv("HOME", root.c_str(), 1) == 0);
    CHECK(setenv("XDG_DATA_HOME", (root / "data").c_str(), 1) == 0);
    CHECK(setenv("GIO_USE_VFS", "local", 1) == 0);
    fs::create_directory(root / "data");

    auto file = root / "original";
    auto other = root / "other";
    CHECK(std::ofstream(file) << "first");
    CHECK(std::ofstream(other) << "second");
    auto target = snapshot(file);

    // Force a trash failure before GLib caches its data directory.
    pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        if (setenv("XDG_DATA_HOME", other.c_str(), 1) != 0) _exit(2);
        _exit(!dsa::trash(target).empty() && fs::exists(file) ? 0 : 1);
    }
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);

    CHECK(!dsa::renameTo(target, "other").empty());
    CHECK(fs::file_size(other) == 6);
    for (auto invalid : {"", ".", "..", "../escaped", "/absolute", "child/name"})
        CHECK(!dsa::renameTo(target, invalid).empty());
    CHECK(!dsa::renameTo(target, std::string("name\0suffix", 11)).empty());
    CHECK(dsa::renameTo(target, "new 名").empty());
    CHECK(!fs::exists(file));
    CHECK(std::ofstream(file) << "replacement");
    CHECK(!dsa::renameTo(target, "stale").empty());
    CHECK(!dsa::trash(target).empty());
    CHECK(!dsa::removePermanently(target).empty());
    CHECK(fs::file_size(file) == 11);

    CHECK(dsa::trash(snapshot(root / "new 名")).empty());
    CHECK(!fs::exists(root / "new 名"));
    CHECK(fs::file_size(root / "data/Trash/files/new 名") == 5);
    CHECK(fs::exists(root / "data/Trash/info/new 名.trashinfo"));
    fs::create_symlink(other, root / "link");
    CHECK(dsa::trash(snapshot(root / "link")).empty());
    CHECK(fs::is_symlink(root / "data/Trash/files/link") && fs::file_size(other) == 6);

    auto tree = root / "tree";
    fs::create_directories(tree / "subdir/nested");
    fs::create_directory_symlink(root, tree / "parent-link");
    CHECK(!dsa::removePermanently(snapshot(tree / "parent-link/other")).empty());
    fs::create_symlink(other, tree / "subdir/link");
    fs::create_symlink("missing", tree / "dangling");
    CHECK(dsa::removePermanently(snapshot(tree / "dangling")).empty());
    fs::create_hard_link(other, tree / "hardlink");
    CHECK(mkfifo((tree / "pipe").c_str(), 0600) == 0);
    for (int i = 0; i < 400; ++i)
        CHECK(std::ofstream(tree / "subdir/nested" / std::to_string(i)) << i);
    CHECK(dsa::removePermanently(snapshot(tree)).empty());
    CHECK(!fs::exists(tree) && fs::file_size(other) == 6);
}

int main() {
    auto pattern = (fs::canonical(fs::temp_directory_path()) / "dsa-fileops-XXXXXX").string();
    if (!mkdtemp(pattern.data())) return 1;
    try {
        exercise(pattern);
        fs::remove_all(pattern);
        std::cout << "File operations passed\n";
    } catch (const std::exception& e) {
        std::cerr << "File operations failed: " << e.what() << '\n';
        fs::remove_all(pattern);
        return 1;
    }
}
