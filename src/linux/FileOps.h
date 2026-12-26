#pragma once

#include <cstdint>
#include <string>

namespace dsa {

// Snapshot taken before presenting a menu or confirmation. The parent path
// must be canonical. The leaf may be a symlink (including a dangling one).
struct Target {
    std::string path;
    uint64_t dev;
    uint64_t ino;
};

// Blocking operations for worker threads. Empty means success.
std::string trash(const Target& target);
std::string removePermanently(const Target& target);
std::string renameTo(const Target& target, const std::string& newName);

} // namespace dsa
