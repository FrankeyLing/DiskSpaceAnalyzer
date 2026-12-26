#include "FileOps.h"

#include <gio/gio.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace dsa {
namespace {

constexpr auto changed = "The item changed since the scan. Refresh and try again.";

struct Fd {
    explicit Fd(int fd) : value(fd) {}
    ~Fd() { if (value >= 0) close(value); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int value;
};

std::string openError(int code) {
    if (code == EXDEV) return "Cannot modify a mount point or cross into another mount.";
    if (code == ENOSYS) return "Safe file operations require Linux 5.6 or newer.";
    return g_strerror(code);
}

// The chosen parent may itself be on any mount. From there on, disallow
// even bind mounts on the same device. O_PATH pins the leaf without reading
// it, blocking on a pipe, or following the target of a symbolic link.
int pin(int parent, const char* path, bool directory) {
    open_how how{};
    how.flags = O_PATH | O_CLOEXEC | (directory ? O_DIRECTORY : O_NOFOLLOW);
    how.resolve = RESOLVE_NO_SYMLINKS | (directory ? 0 : RESOLVE_NO_XDEV);
    return static_cast<int>(syscall(SYS_openat2, parent, path, &how, sizeof(how)));
}

bool validName(std::string_view name) {
    return !name.empty() && name != "." && name != ".." &&
           name.find('/') == std::string_view::npos && name.find('\0') == std::string_view::npos;
}

template<class Action>
std::string withTarget(const Target& target, Action action) {
    const std::filesystem::path path(target.path);
    const auto name = path.filename().native();
    if (!path.is_absolute() || !validName(name) || target.path.find('\0') != std::string::npos ||
        path.lexically_normal().native() != target.path)
        return "Invalid target path.";

    Fd parent(pin(AT_FDCWD, path.parent_path().c_str(), true));
    if (parent.value < 0) return openError(errno);
    Fd item(pin(parent.value, name.c_str(), false));
    if (item.value < 0) return openError(errno);
    struct stat st{};
    if (fstat(item.value, &st) < 0) return g_strerror(errno);
    if (st.st_dev != target.dev || st.st_ino != target.ino) return changed;
    return action(parent.value, name, item.value, st);
}

struct CloseDir {
    void operator()(DIR* dir) const { closedir(dir); }
};

struct Folder {
    std::unique_ptr<DIR, CloseDir> dir;
    std::string name;
    struct stat identity;
};

std::string unlinkChecked(int parent, const char* name, const struct stat& expected) {
    struct stat current{};
    if (fstatat(parent, name, &current, AT_SYMLINK_NOFOLLOW) < 0) return g_strerror(errno);
    if (current.st_ino != expected.st_ino || current.st_dev != expected.st_dev) return changed;
    if (unlinkat(parent, name, S_ISDIR(expected.st_mode) ? AT_REMOVEDIR : 0) < 0)
        return g_strerror(errno);
    return {};
}

// Traverse relative to already-open directories. Keep one directory stream
// per level so deep trees need neither long paths nor recursive stack frames.
std::string erase(int base, const std::string& name, int item, const struct stat& st) {
    std::vector<Folder> stack;
    auto visit = [&](int parent, const char* leaf, int fd, const struct stat& info) -> std::string {
        if (!S_ISDIR(info.st_mode)) return unlinkChecked(parent, leaf, info);
        int reader = openat(fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (reader < 0) return g_strerror(errno);
        DIR* dir = fdopendir(reader);
        if (!dir) {
            const int code = errno;
            close(reader);
            return g_strerror(code);
        }
        stack.push_back({std::unique_ptr<DIR, CloseDir>(dir), leaf, info});
        return {};
    };

    auto error = visit(base, name.c_str(), item, st);
    while (error.empty() && !stack.empty()) {
        auto& folder = stack.back();
        errno = 0;
        const auto* entry = readdir(folder.dir.get());
        if (!entry) {
            if (errno) return g_strerror(errno);
            int parent = stack.size() == 1 ? base : dirfd(stack[stack.size() - 2].dir.get());
            error = unlinkChecked(parent, folder.name.c_str(), folder.identity);
            stack.pop_back();
            continue;
        }
        if (!validName(entry->d_name)) continue; // . and ..
        int parent = dirfd(folder.dir.get());
        Fd child(pin(parent, entry->d_name, false));
        if (child.value < 0) return openError(errno);
        struct stat info{};
        if (fstat(child.value, &info) < 0) return g_strerror(errno);
        error = visit(parent, entry->d_name, child.value, info);
    }
    return error;
}

} // namespace

std::string removePermanently(const Target& target) {
    return withTarget(target, erase);
}

std::string renameTo(const Target& target, const std::string& newName) {
    if (!validName(newName)) return "Enter a single filename without a slash.";
    return withTarget(target, [&](int parent, const std::string& name, int, const struct stat&) -> std::string {
        if (name != newName && renameat2(parent, name.c_str(), parent, newName.c_str(), RENAME_NOREPLACE) < 0)
            return g_strerror(errno);
        return {};
    });
}

std::string trash(const Target& target) {
    return withTarget(target, [&](int, const std::string&, int, const struct stat&) {
        GFile* file = g_file_new_for_path(target.path.c_str());
        GError* error = nullptr;
        bool moved = g_file_trash(file, nullptr, &error);
        g_object_unref(file);
        std::string message;
        if (!moved) message = error ? error->message : "Unable to move the item to Trash.";
        g_clear_error(&error);
        return message;
    });
}

} // namespace dsa
