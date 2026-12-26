#include "Scanner.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <set>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace dsa {
namespace {
using Metadata = struct statx;
using Id = std::pair<uint64_t, uint64_t>;
using Links = std::set<Id>;
using Clock = std::chrono::steady_clock;
using Publisher = std::function<void(std::vector<Item>)>;

struct CloseDir {
    void operator()(DIR* dir) const { closedir(dir); }
};
using Directory = std::unique_ptr<DIR, CloseDir>;

bool metadata(int parent, const char* name, Metadata& info) {
    constexpr unsigned fields = STATX_MNT_ID | STATX_INO | STATX_TYPE | STATX_MTIME |
                                STATX_BLOCKS | STATX_SIZE | STATX_NLINK;
    if (statx(parent, name, AT_EMPTY_PATH | AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT,
              fields, &info) != 0)
        return false;
    if ((info.stx_mask & fields) != fields) {
        errno = EOPNOTSUPP;
        return false;
    }
    return true;
}

Id identity(const Metadata& info) {
    return {makedev(info.stx_dev_major, info.stx_dev_minor), info.stx_ino};
}

Kind kind(const Metadata& info) {
    if (S_ISDIR(info.stx_mode)) return Kind::Directory;
    if (S_ISREG(info.stx_mode)) return Kind::File;
    if (S_ISLNK(info.stx_mode)) return Kind::Symlink;
    return Kind::Other;
}

bool skipMount(const Metadata& info, uint64_t mount) {
    // Comparing st_dev alone misses bind mounts of the same filesystem.
    return info.stx_mnt_id != mount || (info.stx_attributes & STATX_ATTR_AUTOMOUNT);
}

// A null result with nonzero errno is a read failure, not end of directory.
const char* nextName(DIR* dir) {
    for (;;) {
        errno = 0;
        auto entry = readdir(dir);
        if (!entry) return nullptr;
        if (std::strcmp(entry->d_name, ".") && std::strcmp(entry->d_name, ".."))
            return entry->d_name;
    }
}

Directory openChild(int parent, const char* name, uint64_t mount, Id expected) {
    int fd = openat(parent, name, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (fd == -1) return {};
    // Recheck after opening. A mount or rename may have replaced the entry
    // between the original statx call and this descent.
    Metadata info;
    if (metadata(fd, "", info) && !skipMount(info, mount) && identity(info) == expected) {
        if (DIR* dir = fdopendir(fd)) return Directory(dir);
    }
    close(fd);
    return {};
}

void addSize(Item& row, const Metadata& info) {
    // Match du --apparent-size on Ubuntu. Directory storage contributes
    // allocated blocks, but the logical lengths only cover files and links.
    const auto length = (S_ISREG(info.stx_mode) || S_ISLNK(info.stx_mode)) ? info.stx_size : 0;
    if (info.stx_blocks > (UINT64_MAX - row.allocated) / 512 ||
        length > UINT64_MAX - row.apparent) {
        ++row.errors;
        return;
    }
    row.allocated += info.stx_blocks * 512;
    row.apparent += length;
}

class Updates {
public:
    explicit Updates(const Publisher& publish) : publish_(publish) {}

    void put(Item row) {
        rows_.push_back(std::move(row));
        if (rows_.size() >= 256 || Clock::now() >= deadline_) flush();
    }
    void progress(const Item& row) {
        if (Clock::now() >= deadline_) put(row);
    }
    void flush() {
        if (rows_.empty()) return;
        publish_(std::move(rows_));
        rows_.clear();
        deadline_ = Clock::now() + std::chrono::milliseconds(200);
    }
private:
    const Publisher& publish_;
    std::vector<Item> rows_;
    Clock::time_point deadline_ = Clock::now() + std::chrono::milliseconds(200);
};

void walk(int parent, uint64_t mount, Item& row, Links& links,
          const std::atomic<bool>& cancel, Updates& updates) {
    auto first = openChild(parent, row.name.c_str(), mount, {row.dev, row.ino});
    if (!first) {
        ++row.errors;
        return;
    }

    // Only one directory handle per active depth. Relative lookup keeps
    // working when the full path to a descendant is longer than PATH_MAX.
    std::vector<Directory> stack;
    stack.push_back(std::move(first));
    while (!stack.empty() && !cancel.load()) {
        updates.progress(row);
        if (cancel.load()) return;
        DIR* dir = stack.back().get();
        const char* name = nextName(dir);
        if (!name) {
            if (errno) ++row.errors;
            stack.pop_back();
            continue;
        }
        Metadata info;
        if (!metadata(dirfd(dir), name, info)) {
            ++row.errors;
            continue;
        }
        if (skipMount(info, mount)) {
            ++row.mounts;
            continue;
        }
        if (S_ISDIR(info.stx_mode)) {
            auto child = openChild(dirfd(dir), name, mount, identity(info));
            if (child) stack.push_back(std::move(child));
            else ++row.errors;
        } else if (info.stx_nlink > 1 && !links.insert(identity(info)).second) {
            continue;
        }
        addSize(row, info);
    }
}

Result rootError(int error) {
    return {std::error_code(error, std::generic_category()).message(), false};
}
} // namespace

Result scan(const std::string& absoluteDirectory, const std::atomic<bool>& cancel,
            const Publisher& publish) {
    if (cancel.load()) return {{}, true};
    if (absoluteDirectory.empty() || absoluteDirectory.front() != '/' ||
        absoluteDirectory.find('\0') != std::string::npos)
        return rootError(EINVAL);
    Directory root(opendir(absoluteDirectory.c_str()));
    if (!root) return rootError(errno);
    const int fd = dirfd(root.get());
    Metadata rootInfo;
    if (!metadata(fd, "", rootInfo)) return rootError(errno);
    const uint64_t mount = rootInfo.stx_mnt_id;

    // Publish the listing first. Only folders and multiply-linked entries
    // need another pass, in a stable order independent of readdir order.
    auto byName = [](const Item& a, const Item& b) { return a.name < b.name; };
    std::set<Item, decltype(byName)> pending(byName);
    Updates updates(publish);
    while (!cancel.load()) {
        const char* name = nextName(root.get());
        if (!name) {
            const int error = errno;
            updates.flush();
            if (error) return rootError(error);
            break;
        }
        Item row;
        row.name = name;
        row.complete = true;
        Metadata info;
        if (!metadata(fd, name, info)) {
            ++row.errors;
        } else {
            row.kind = kind(info);
            const Id id = identity(info);
            row.dev = id.first;
            row.ino = id.second;
            row.modified = info.stx_mtime.tv_sec;
            if (skipMount(info, mount)) {
                ++row.mounts;
                row.mountPoint = true;
            } else {
                addSize(row, info);
                if (row.kind == Kind::Directory || info.stx_nlink > 1) {
                    row.complete = false;
                    pending.insert(row);
                    if (row.kind != Kind::Directory) row.allocated = row.apparent = 0;
                }
            }
        }
        updates.put(std::move(row));
    }

    Links links;
    while (!pending.empty() && !cancel.load()) {
        Item row = std::move(pending.extract(pending.begin()).value());
        if (row.kind == Kind::Directory) {
            walk(fd, mount, row, links, cancel, updates);
        } else if (!links.emplace(row.dev, row.ino).second) {
            row.allocated = row.apparent = 0;
            row.duplicate = true;
        }
        if (cancel.load()) break;
        row.complete = true;
        updates.put(std::move(row));
    }
    if (!cancel.load()) updates.flush();
    return {{}, cancel.load()};
}
} // namespace dsa
