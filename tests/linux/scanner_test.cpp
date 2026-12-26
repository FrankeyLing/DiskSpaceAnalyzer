#include "Scanner.h"

#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
using Rows = std::map<std::string, dsa::Item>;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    fs::path path;
    Fixture() {
        auto pattern = (fs::temp_directory_path() / "dsa-scanner-XXXXXX").string();
        check(mkdtemp(pattern.data()) != nullptr, "mkdtemp");
        path = pattern;
    }
    ~Fixture() {
        std::error_code error;
        fs::remove_all(path, error);
        if (error) std::cerr << "Fixture cleanup failed: " << error.message() << '\n';
    }
};

struct Size {
    uint64_t allocated = 0;
    uint64_t apparent = 0;
    void add(const fs::path& path, int parent = AT_FDCWD) {
        struct stat st;
        check(fstatat(parent, path.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0, "fstatat");
        allocated += static_cast<uint64_t>(st.st_blocks) * 512;
        if (S_ISREG(st.st_mode) || S_ISLNK(st.st_mode)) apparent += st.st_size;
    }
    void verify(const dsa::Item& row) const {
        check(row.complete && !row.errors && !row.mounts, "incomplete measurement");
        check(row.allocated == allocated && row.apparent == apparent, "wrong byte totals");
    }
};

Rows collect(const fs::path& path) {
    std::atomic<bool> cancel{false};
    Rows rows;
    const auto result = dsa::scan(path, cancel, [&](std::vector<dsa::Item> batch) {
        for (auto& row : batch) {
            check(!rows[row.name].complete, "unexpected update after completion");
            rows[row.name] = std::move(row);
        }
    });
    check(result.error.empty() && !result.cancelled, "scan failed");
    for (const auto& entry : rows) check(entry.second.complete, "missing final update");
    return rows;
}

void testSizes() {
    Fixture temp;
    const auto& dir = temp.path;
    check(collect(dir).empty(), "empty directory");
    fs::create_directory(dir / "z");
    fs::create_directory(dir / "a");
    std::ofstream(dir / "z" / "file") << "one inode";
    fs::create_hard_link(dir / "z" / "file", dir / "alias");
    fs::create_hard_link(dir / "z" / "file", dir / "a" / "file");
    fs::create_hard_link(dir / "z" / "file", dir / "a" / "second");
    fs::create_directory_symlink("..", dir / "a" / "loop");
    fs::create_symlink("missing", dir / "broken");
    std::ofstream(dir / ".sparse") << "x";
    fs::resize_file(dir / ".sparse", 1ULL << 34);
    const std::string raw = "raw \xff\n";
    std::ofstream(dir / raw) << "raw";
    check(mkfifo((dir / "pipe").c_str(), 0600) == 0, "mkfifo");

    const auto rows = collect(dir);
    check(rows.size() == 7, "unexpected number of direct children");
    Size first;
    for (const char* name : {"a", "a/file", "a/loop"}) first.add(dir / name);
    first.verify(rows.at("a"));
    check(rows.at("a").apparent == 11, "file and symlink lengths");
    check(rows.at("z").apparent == 0, "directory size counted as a file length");
    check(rows.at("a").kind == dsa::Kind::Directory, "directory kind");
    Size{}.verify(rows.at("alias"));
    check(rows.at("alias").duplicate, "missing hard link marker");
    for (const auto& name : {"z", "broken", ".sparse", raw.c_str(), "pipe"}) {
        Size size;
        size.add(dir / name);
        size.verify(rows.at(name));
    }
    const auto& sparse = rows.at(".sparse");
    check(sparse.apparent > sparse.allocated, "sparse hole counted as allocated");
    check(rows.at("broken").kind == dsa::Kind::Symlink, "broken link kind");
    check(rows.at("pipe").kind == dsa::Kind::Other, "fifo kind");
    const auto& file = rows.at(raw);
    struct stat st;
    check(lstat((dir / raw).c_str(), &st) == 0, "lstat");
    check(file.kind == dsa::Kind::File && file.dev == st.st_dev && file.ino == st.st_ino &&
          file.modified == st.st_mtime, "wrong file identity or timestamp");

    fs::create_hard_link(dir / "alias", dir / "0-first");
    const auto rescanned = collect(dir);
    Size direct;
    direct.add(dir / "0-first");
    direct.verify(rescanned.at("0-first"));
    check(!rescanned.at("0-first").duplicate && rescanned.at("alias").duplicate,
          "wrong hard link owner after refresh");
    Size folder;
    folder.add(dir / "a");
    folder.add(dir / "a/loop");
    folder.verify(rescanned.at("a"));
}

void testLongPath() {
    Fixture temp;
    int fd = open(temp.path.c_str(), O_DIRECTORY | O_RDONLY);
    check(fd >= 0, "open root");
    Size expected;
    const std::string name(160, 'd');
    for (int i = 0; i < 32; ++i) {
        check(mkdirat(fd, name.c_str(), 0700) == 0, "mkdirat");
        if (i > 0) expected.add(".", fd);
        const int child = openat(fd, name.c_str(), O_DIRECTORY | O_RDONLY);
        close(fd);
        check(child >= 0, "openat");
        fd = child;
    }
    check(symlinkat("/", fd, "leaf") == 0, "symlinkat");
    expected.add(".", fd);
    expected.add("leaf", fd);
    close(fd);
    expected.verify(collect(temp.path).at(name));
}

void testErrors() {
    Fixture temp;
    const auto dir = temp.path / "folder";
    std::atomic<bool> cancel{false};
    auto reject = [](auto) { throw std::runtime_error("published invalid root"); };
    check(!dsa::scan(dir, cancel, reject).error.empty(), "missing root");
    check(!dsa::scan(".", cancel, reject).error.empty(), "relative root");
    fs::create_directory(dir);
    if (geteuid() != 0) {
        fs::permissions(dir, fs::perms::none);
        auto rows = collect(temp.path);
        fs::permissions(dir, fs::perms::owner_all);
        check(rows.at("folder").errors == 1, "missing permission error");
    }
    // Swap the child before descent. The replacement must never be traversed.
    dsa::Item final;
    auto result = dsa::scan(temp.path, cancel, [&](const auto& batch) {
        for (const auto& row : batch) {
            if (!row.complete) {
                fs::rename(dir, temp.path / "old");
                fs::create_directory_symlink(".", dir);
            } else {
                final = row;
            }
        }
    });
    check(result.error.empty() && final.complete && final.errors == 1, "stale directory");
}

void testCancellationAndMounts() {
    Fixture temp;
    for (int i = 0; i < 600; ++i) std::ofstream(temp.path / std::to_string(i)) << i;
    std::atomic<bool> cancel{true};
    int calls = 0;
    auto stop = [&](const auto&) { cancel = true; ++calls; };
    check(dsa::scan(temp.path, cancel, stop).cancelled && !calls, "early cancellation");
    cancel = false;
    check(dsa::scan(temp.path, cancel, stop).cancelled && calls == 1, "batch cancellation");

    struct stat root, proc;
    if (stat("/", &root) || stat("/proc", &proc) || root.st_dev == proc.st_dev) return;
    cancel = false;
    bool found = false;
    // Stop as soon as the root listing contains /proc, before descending.
    const auto result = dsa::scan("/", cancel, [&](const auto& batch) {
        for (const auto& row : batch) {
            if (row.name != "proc") continue;
            found = row.mountPoint && row.mounts == 1 && row.complete &&
                    !row.allocated && !row.apparent && !row.errors;
            cancel = true;
        }
    });
    check(found && result.cancelled, "mount was not skipped");
}
} // namespace

int main() try {
    testSizes();
    testLongPath();
    testErrors();
    testCancellationAndMounts();
    std::cout << "Linux scanner tests passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "Linux scanner test failure: " << error.what() << '\n';
    return 1;
}
