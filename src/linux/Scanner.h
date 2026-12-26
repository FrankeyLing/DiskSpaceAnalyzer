#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace dsa {

enum class Kind { File, Directory, Symlink, Other };

struct Item {
    std::string name; // Raw filename bytes, also the key for progress updates.
    Kind kind = Kind::Other;
    uint64_t dev = 0;
    uint64_t ino = 0;
    int64_t modified = 0; // Seconds since the Unix epoch.
    uint64_t allocated = 0; // Bytes in allocated blocks, including directories.
    uint64_t apparent = 0; // Lengths of regular files and symbolic links.
    uint64_t errors = 0;
    uint64_t mounts = 0;
    bool complete = false;
    bool duplicate = false; // This item's hard link was counted in another row.
    bool mountPoint = false; // This entry itself is a skipped mount.
};

struct Result {
    std::string error; // Root open, metadata or enumeration failure.
    bool cancelled = false;
};

// Runs on the caller's thread. Replace earlier rows by name on each update.
// Totals include the immediate child itself, excluding nested mounts. Each
// hard link group is charged once to its first top-level name in byte order.
Result scan(const std::string& absoluteDirectory, const std::atomic<bool>& cancel,
            const std::function<void(std::vector<Item>)>& publish);

} // namespace dsa
