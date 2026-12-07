#include "user_profile.h"

#include "engine_platform.h"

#include <array>
#include <cerrno>
#include <fcntl.h>
#include <optional>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace dk::portmaster {
namespace {
constexpr char filename[] = "TACTICS.CFG";
constexpr std::size_t max_bytes = 4U * 1024U * 1024U;

struct Fd {
    int value;
    ~Fd() { if (value >= 0) ::close(value); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    explicit Fd(int fd) : value(fd) {}
};

[[noreturn]] void io_error(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

int open_directory(const char* name, bool create) {
    auto assets = EnginePlatform::current().gamedata();
    while (assets.has_relative_path() && (!assets.has_filename() || assets.filename() == "."))
        assets = assets.parent_path();
    const auto base = assets.parent_path();
    const Fd parent(::open(base.empty() ? "." : base.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (parent.value < 0) io_error("Open port directory");
    if (create && ::mkdirat(parent.value, name, 0700) < 0 && errno != EEXIST)
        io_error("Create writable port directory");
    const auto fd = ::openat(parent.value, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) io_error("Open writable port directory");
    return fd;
}

std::string read_text(std::FILE* stream) {
    struct stat status{};
    if (::fstat(fileno(stream), &status) < 0) io_error("Stat tactics config");
    if (!S_ISREG(status.st_mode) || status.st_size <= 0 ||
        static_cast<std::uintmax_t>(status.st_size) > max_bytes)
        throw std::runtime_error("Unexpected tactics config type or size");
    std::string text(static_cast<std::size_t>(status.st_size), '\0');
    if (std::fread(text.data(), 1, text.size(), stream) != text.size() ||
        std::fgetc(stream) != EOF || std::ferror(stream) || text.find('\0') != text.npos)
        throw std::runtime_error("Tactics config is truncated, changing, or not text");
    return text;
}

std::optional<std::string> read_at(int dir) {
    const int fd = ::openat(dir, filename, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        if (errno == ENOENT) return std::nullopt;
        io_error("Open conf/TACTICS.CFG");
    }
    std::unique_ptr<std::FILE, CloseFile> stream(::fdopen(fd, "rb"));
    if (!stream) {
        const auto code = errno;
        ::close(fd);
        throw std::system_error(code, std::generic_category(), "Read conf/TACTICS.CFG");
    }
    return read_text(stream.get());
}

void publish(int dir, std::string_view text, bool replace) {
    if (text.empty() || text.size() > max_bytes) throw std::invalid_argument("Invalid tactics config size");
    for (unsigned i = 0; i < 32; ++i) {
        const auto name = ".tactics-" + std::to_string(::getpid()) + '-' + std::to_string(i);
        Fd temp(::openat(dir, name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
        if (temp.value < 0) {
            if (errno == EEXIST) continue;
            io_error("Create temporary tactics config");
        }
        struct Cleanup {
            int dir;
            const std::string& name;
            ~Cleanup() { ::unlinkat(dir, name.c_str(), 0); }
        } cleanup{dir, name};
        while (!text.empty()) {
            const auto count = ::write(temp.value, text.data(), text.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) io_error("Write tactics config");
            if (count == 0) throw std::runtime_error("Incomplete tactics config write");
            text.remove_prefix(static_cast<std::size_t>(count));
        }
        if (::fsync(temp.value) < 0) io_error("Flush tactics config");
        const auto status = ::syscall(SYS_renameat2, dir, name.c_str(), dir, filename,
                                      replace ? 0U : RENAME_NOREPLACE);
        if (status != 0) io_error("Publish tactics config");
        return;
    }
    throw std::runtime_error("No free temporary tactics config name");
}

std::string_view trim(std::string_view value) {
    constexpr std::string_view blanks = " \t\r";
    const auto first = value.find_first_not_of(blanks);
    return first == value.npos ? std::string_view{} :
        value.substr(first, value.find_last_not_of(blanks) - first + 1);
}

bool equal(std::string_view lhs, std::string_view rhs) {
    return lhs.size() == rhs.size() && (lhs.empty() || ::strncasecmp(lhs.data(), rhs.data(), lhs.size()) == 0);
}

void update(std::string& document, const ProfileUpdate& field) {
    if (field.section.empty() || field.key.empty() ||
        field.section.find('\0') != field.section.npos ||
        field.key.find('\0') != field.key.npos ||
        field.value.find('\0') != field.value.npos ||
        field.section.find_first_of("[]\r\n") != field.section.npos ||
        field.key.find_first_of("=\r\n") != field.key.npos ||
        field.value.find_first_of("\r\n") != field.value.npos)
        throw std::invalid_argument("Invalid tactics profile setting");
    const auto line = std::string(field.key) + '=' + std::string(field.value);
    const char* endline = document.find("\r\n") == document.npos ? "\n" : "\r\n";
    bool in_section = false;
    auto insertion = document.npos;
    for (std::size_t cursor = 0; cursor < document.size();) {
        const auto start = cursor;
        const auto newline = document.find('\n', start);
        cursor = newline == document.npos ? document.size() : newline + 1;
        const auto current = trim(std::string_view(document).substr(start, cursor - start - (newline != document.npos)));
        if (current.starts_with('[')) {
            if (in_section && insertion == document.npos) insertion = start;
            const auto closing = current.find(']');
            in_section = closing != current.npos && equal(trim(current.substr(1, closing - 1)), field.section);
        } else if (in_section && !current.empty() && current.front() != ';' && current.front() != '#') {
            const auto split = current.find('=');
            if (split != current.npos && equal(trim(current.substr(0, split)), field.key)) {
                document.replace(start, cursor - start, line + endline);
                return;
            }
        }
    }
    if (insertion != document.npos) document.insert(insertion, line + endline);
    else {
        if (!document.ends_with('\n')) document += endline;
        if (!in_section) { document += '['; document += field.section; document += ']'; document += endline; }
        document += line + endline;
    }
}
} // namespace

void seed_user_profile() {
    const Fd dir(open_directory("conf", true));
    if (::flock(dir.value, LOCK_EX | LOCK_NB) < 0) io_error("Lock tactics config directory");
    if (read_at(dir.value)) return;
    auto& platform = EnginePlatform::current();
    const auto close = [&platform](std::FILE* file) { platform.close_asset_stream(file); };
    std::unique_ptr<std::FILE, decltype(close)> stock(platform.open_asset_stream(filename), close);
    publish(dir.value, read_text(stock.get()), false);
}

std::string read_user_profile() {
    const Fd dir(open_directory("conf", false));
    auto config = read_at(dir.value);
    if (!config) throw std::runtime_error("Missing conf/TACTICS.CFG");
    return std::move(*config);
}

void write_user_profile(std::span<const ProfileUpdate> updates) {
    const Fd dir(open_directory("conf", false));
    if (::flock(dir.value, LOCK_EX | LOCK_NB) < 0) io_error("Lock tactics config directory");
    auto config = read_at(dir.value);
    if (!config) throw std::runtime_error("Missing conf/TACTICS.CFG");
    for (const auto& field : updates) update(*config, field);
    publish(dir.value, *config, true);
}

void ensure_save_directory() {
    const Fd dir(open_directory("save", true));
}
} // namespace dk::portmaster
