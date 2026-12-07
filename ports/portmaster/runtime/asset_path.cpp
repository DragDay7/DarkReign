#include "asset_path.h"

#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace dk::portmaster {
namespace {

class Descriptor {
public:
    explicit Descriptor(int value) : value_(value) {}
    ~Descriptor() { if (value_ >= 0) close(value_); }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int get() const { return value_; }
    int release() { return std::exchange(value_, -1); }
    void replace(int value) {
        if (value_ >= 0) close(value_);
        value_ = value;
    }

private:
    int value_;
};

[[noreturn]] void io_error(int code, std::string_view path) {
    throw std::system_error(code, std::generic_category(), std::string(path));
}

char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equal_folded(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower_ascii(a[i]) != lower_ascii(b[i])) return false;
    return true;
}

std::string match_component(int dir, std::string_view wanted) {
    const int listing = openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (listing < 0) io_error(errno, wanted);
    Descriptor descriptor(listing);
    DIR* stream = fdopendir(descriptor.get());
    if (!stream) io_error(errno, wanted);
    descriptor.release();
    const auto close_stream = [](DIR* value) { closedir(value); };
    const std::unique_ptr<DIR, decltype(close_stream)> owner(stream, close_stream);

    std::string match;
    for (;;) {
        errno = 0;
        const auto* entry = readdir(stream);
        if (!entry) {
            if (errno) io_error(errno, wanted);
            break;
        }
        if (!equal_folded(entry->d_name, wanted)) continue;
        if (!match.empty()) {
            throw std::runtime_error("Ambiguous asset path component '" + std::string(wanted) +
                                     "': " + match + " and " + entry->d_name);
        }
        match = entry->d_name;
    }
    if (match.empty()) io_error(ENOENT, wanted);
    return match;
}

int resolve_path(const std::filesystem::path& staged_root, std::string_view legacy_path,
                 std::filesystem::path* actual_relative, bool directory) {
    if (legacy_path.empty() || legacy_path.starts_with('/') || legacy_path.starts_with('\\') ||
        legacy_path.find(':') != legacy_path.npos || legacy_path.find('\0') != legacy_path.npos) {
        throw std::invalid_argument("Expected a relative legacy asset path");
    }
    const auto root = open(staged_root.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (root < 0) io_error(errno, staged_root.native());
    Descriptor current(root);
    if (directory && legacy_path == ".") return current.release();
    std::filesystem::path actual;
    while (!legacy_path.empty()) {
        const auto end = legacy_path.find_first_of("/\\");
        auto component = legacy_path.substr(0, end);
        const bool last = end == legacy_path.npos;
        if (!last) {
            legacy_path.remove_prefix(end + 1);
            if (legacy_path.empty()) throw std::invalid_argument("Unexpected trailing asset separator");
        }
        if (component == "." && !last) continue;
        if (component.empty() || component == "." || component == "..")
            throw std::invalid_argument("Invalid legacy asset path component");
        if (actual.empty() && equal_folded(component, "$GAME")) component = "dark";
        if (component.starts_with('$')) throw std::invalid_argument("Unknown legacy asset path macro");
        const auto name = match_component(current.get(), component);
        actual /= name;
        const int next = openat(current.get(), name.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC |
                                (last && !directory ? O_NONBLOCK : O_DIRECTORY));
        if (next < 0) io_error(errno, actual.native());
        current.replace(next);
        if (last) {
            struct stat metadata{};
            if (fstat(next, &metadata) < 0) io_error(errno, actual.native());
            if (directory ? !S_ISDIR(metadata.st_mode) : !S_ISREG(metadata.st_mode))
                io_error(EINVAL, actual.native());
            if (actual_relative) *actual_relative = std::move(actual);
            return current.release();
        }
    }
    throw std::invalid_argument("Empty legacy asset path");
}

} // namespace

int open_asset(const std::filesystem::path& staged_root, std::string_view legacy_path,
               std::filesystem::path* actual_relative) {
    return resolve_path(staged_root, legacy_path, actual_relative, false);
}

bool remove_save_entry(const std::filesystem::path& save_directory, std::string_view filename) {
    if (filename.find_first_of("/\\") != filename.npos || filename.find('\0') != filename.npos ||
        !filename.ends_with(".sav") || filename.starts_with('.'))
        throw std::invalid_argument("Expected a save filename");
    try {
        Descriptor directory(resolve_path(save_directory, ".", nullptr, true));
        const auto actual = match_component(directory.get(), filename);
        struct stat metadata{};
        if (fstatat(directory.get(), actual.c_str(), &metadata, AT_SYMLINK_NOFOLLOW) < 0)
            io_error(errno, actual);
        if (!S_ISREG(metadata.st_mode)) return false;
        if (unlinkat(directory.get(), actual.c_str(), 0) < 0) io_error(errno, actual);
        return true;
    } catch (const std::system_error& error) {
        if (error.code() != std::errc::no_such_file_or_directory) throw;
        return false;
    }
}

std::vector<std::string> find_assets(const std::filesystem::path& staged_root, std::string_view directory,
                                     std::string_view pattern) {
    if (pattern.find_first_of("/\\:") != pattern.npos || pattern.find('\0') != pattern.npos)
        throw std::invalid_argument("Expected a directory entry pattern");
    auto fold = [](std::string name) {
        std::transform(name.begin(), name.end(), name.begin(), lower_ascii);
        return name;
    };
    const auto filter = fold(std::string(pattern == "*.*" ? "*" : pattern));
    Descriptor descriptor(resolve_path(staged_root, directory, nullptr, true));
    DIR* stream = fdopendir(descriptor.get());
    if (!stream) io_error(errno, directory);
    descriptor.release();
    const auto close_stream = [](DIR* value) { closedir(value); };
    const std::unique_ptr<DIR, decltype(close_stream)> owner(stream, close_stream);
    std::vector<std::string> names;
    for (;;) {
        errno = 0;
        const auto* entry = readdir(stream);
        if (!entry) {
            if (errno) io_error(errno, directory);
            break;
        }
        auto name = fold(entry->d_name);
        if (fnmatch(filter.c_str(), name.c_str(), FNM_NOESCAPE) != 0) continue;
        struct stat metadata{};
        if (fstatat(dirfd(stream), entry->d_name, &metadata, AT_SYMLINK_NOFOLLOW) < 0)
            io_error(errno, name);
        if (S_ISREG(metadata.st_mode)) names.push_back(std::move(name));
    }
    std::sort(names.begin(), names.end());
    if (std::adjacent_find(names.begin(), names.end()) != names.end())
        throw std::runtime_error("Ambiguous spelling in asset directory: " + std::string(directory));
    return names;
}

} // namespace dk::portmaster
