#include "platform/dk_platform.h"

#include "asset_path.h"
#include "core/debug.h"
#include "engine_platform.h"
#include "core/tlog.h"

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace dk::portmaster {
namespace {
EnginePlatform* active;

void log_message(int, const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
    std::fputc('\n', stderr);
}

[[noreturn]] void engine_error(int, const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
    std::fputc('\n', stderr);
    std::abort();
}

std::string save_name(std::string_view path) {
    if (path.starts_with("./") || path.starts_with(".\\")) path.remove_prefix(2);
    const auto separator = path.find_first_of("/\\");
    if (separator != path.npos) {
        const auto folder = path.substr(0, separator);
        if (folder.size() != 4 || strncasecmp(folder.data(), "save", 4) != 0)
            throw std::invalid_argument("Game save path must be relative to the save directory");
        path.remove_prefix(separator + 1);
    }
    if (path.empty() || path.size() > 240 || path.starts_with('.') ||
        path.find_first_of("/\\:*?\"<>|") != path.npos ||
        std::any_of(path.begin(), path.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        throw std::invalid_argument("Invalid save filename");
    std::string result(path);
    for (auto& character : result)
        if (character >= 'A' && character <= 'Z') character = static_cast<char>(character + 'a' - 'A');
    return result;
}
}

struct EnginePlatform::PendingSave {
    explicit PendingSave(int directory) : directory(directory) {}
    ~PendingSave() {
        if (!temporary.empty()) ::unlinkat(directory, temporary.c_str(), 0);
        ::close(directory);
    }
    int directory;
    std::string temporary, destination;
};

EnginePlatform::EnginePlatform(const std::filesystem::path& gamedata)
    : image_(gamedata / "dkreign.exe"), root_(gamedata) {
    if (active) throw std::logic_error("Only one game image may be active");
    bind(0x00461C90U, &log_message);
    bind<void (*)(int, const char*, ...)>(0x004809B0U, &engine_error);
    bind(0x00428740U, &Debug_Assert);
    bind(0x007DD488U, +[]() { return current().milliseconds(); });
    active = this;
}

EnginePlatform::~EnginePlatform() { active = nullptr; }

EnginePlatform& EnginePlatform::current() noexcept {
    if (!active) {
        std::fputs("The PortMaster engine was used before data initialization\n", stderr);
        std::abort();
    }
    return *active;
}

std::uint32_t EnginePlatform::milliseconds() const noexcept {
    const auto elapsed = std::chrono::steady_clock::now() - epoch_;
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
}

std::FILE* EnginePlatform::open_asset_stream(const char* path) {
    return adopt_stream(open_asset(root_, path), "rb");
}

std::FILE* EnginePlatform::adopt_stream(int descriptor, const char* mode) {
    auto* stream = fdopen(descriptor, mode);
    if (!stream) {
        const auto error = errno;
        ::close(descriptor);
        throw std::system_error(error, std::generic_category(), "fdopen");
    }
    const auto id = files_.add(std::unique_ptr<std::FILE, CloseFile>{stream});
    try {
        file_ids_.emplace(stream, id);
    } catch (...) {
        files_.remove(id);
        throw;
    }
    return stream;
}

std::filesystem::path EnginePlatform::save_directory() const {
    auto asset_root = root_;
    while (asset_root.has_relative_path() && (!asset_root.has_filename() || asset_root.filename() == "."))
        asset_root = asset_root.parent_path();
    auto parent = asset_root.parent_path();
    if (parent.empty()) parent = ".";
    return parent / "save";
}

bool EnginePlatform::remove_save(const char* path) {
    std::string name;
    try {
        name = save_name(path);
    } catch (const std::invalid_argument&) {
        return false;
    }
    return remove_save_entry(save_directory(), name);
}

std::FILE* EnginePlatform::open_save_stream(const char* path, bool create) {
    const auto name = save_name(path);
    const auto saves = save_directory();
    const auto fail = [&](int code) -> std::FILE* {
        if (code == ENOENT || code == EEXIST) return nullptr;
        throw std::system_error(code, std::generic_category(), saves.native());
    };
    if (!create) {
        try {
            return adopt_stream(open_asset(saves, name), "rb");
        } catch (const std::system_error& error) {
            return fail(error.code().value());
        }
    }
    if (::mkdir(saves.c_str(), 0700) != 0 && errno != EEXIST) return fail(errno);
    const auto dir = ::open(saves.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0) return fail(errno);
    PendingSave listing(dir);
    try {
        const auto existing = open_asset(saves, name);
        ::close(existing);
        return nullptr;
    } catch (const std::system_error& error) {
        if (error.code() != std::errc::no_such_file_or_directory) throw;
    }
    const auto pending_dir = ::fcntl(dir, F_DUPFD_CLOEXEC, 0);
    if (pending_dir < 0) return fail(errno);
    std::unique_ptr<PendingSave> pending;
    try {
        pending = std::make_unique<PendingSave>(pending_dir);
    } catch (...) {
        ::close(pending_dir);
        throw;
    }
    pending->destination = name;
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        auto filename = ".darkreign-" + std::to_string(::getpid()) + "-" + std::to_string(attempt);
        const auto descriptor = ::openat(dir, filename.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (descriptor < 0) {
            if (errno == EEXIST) continue;
            return fail(errno);
        }
        pending->temporary.swap(filename);
        auto* stream = adopt_stream(descriptor, "wb");
        try {
            pending_saves_.emplace(stream, std::move(pending));
        } catch (...) {
            close_asset_stream(stream);
            throw;
        }
        return stream;
    }
    throw std::runtime_error("Could not allocate a disposable save file");
}

bool EnginePlatform::close_save_stream(std::FILE* stream) noexcept {
    auto pending = pending_saves_.extract(stream);
    const bool complete = !std::ferror(stream) && std::fflush(stream) == 0 &&
        (pending.empty() || ::fsync(fileno(stream)) == 0);
    close_asset_stream(stream);
    if (!complete || pending.empty()) return complete;
    const auto& file = *pending.mapped();
    if (::syscall(SYS_renameat2, file.directory, file.temporary.c_str(),
                  file.directory, file.destination.c_str(), RENAME_NOREPLACE) == 0) return true;
    std::fprintf(stderr, "Cannot publish new save %s: %s\n", file.destination.c_str(), std::strerror(errno));
    return false;
}

void EnginePlatform::discard_save_stream(std::FILE* stream) noexcept {
    auto pending = pending_saves_.extract(stream);
    close_asset_stream(stream);
}

void EnginePlatform::close_asset_stream(std::FILE* stream) noexcept {
    if (!stream) return;
    const auto id = file_handle(stream);
    file_ids_.erase(stream);
    files_.remove(id);
}

NativeHandle<std::FILE> EnginePlatform::file_handle(std::FILE* stream) const noexcept {
    return stream ? file_ids_.at(stream) : NativeHandle<std::FILE>{};
}

std::FILE* EnginePlatform::file(NativeHandle<std::FILE> handle) const noexcept {
    return files_.get(handle);
}

} // namespace dk::portmaster

namespace dk {

void __fastcall Debug_Assert(int line, const char* file, const char* expression) {
    std::fprintf(stderr, "%s:%d: engine invariant %s\n", file, line, expression);
    std::abort();
}

void __fastcall Debug_ReleaseFree(void** address) { dk_free(address); }

std::uint32_t __fastcall tlog_type_on(std::uint32_t mask) {
    return portmaster::load_word(reinterpret_cast<const void*>(va_to_addr(0x00727610U))) & mask;
}

void __cdecl tlog(std::uint32_t mask, const char* format, ...) {
    const auto enabled = *reinterpret_cast<const std::uint32_t*>(va_to_addr(0x00727610U));
    auto& file = *reinterpret_cast<StoredData<const char>*>(va_to_addr(0x00727608U));
    if (enabled & mask) {
        if (file) {
            const auto line = *reinterpret_cast<const std::int32_t*>(va_to_addr(0x0072772CU));
            std::fprintf(stderr, "%s:%d: ", file.get(), line);
        }
        std::va_list args;
        va_start(args, format);
        std::vfprintf(stderr, format, args);
        va_end(args);
        std::fputc('\n', stderr);
    }
    file = nullptr;
}

std::uintptr_t va_to_addr(std::uintptr_t va) noexcept {
    if (va > std::numeric_limits<portmaster::LegacyWord>::max()) std::abort();
    return reinterpret_cast<std::uintptr_t>(
        portmaster::EnginePlatform::current().memory().resolve(static_cast<portmaster::LegacyWord>(va), 1));
}

void* dk_malloc(std::uint32_t size) noexcept {
    try {
        auto& memory = portmaster::EnginePlatform::current().memory();
        return memory.resolve(memory.allocate((std::max)(size, 1U)).value, 1);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

void* dk_calloc(std::uint32_t count, std::uint32_t size) noexcept {
    const auto bytes = std::uint64_t{count} * size;
    if (bytes > std::numeric_limits<std::uint32_t>::max()) return nullptr;
    // The engine arena provides zero-initialized storage.
    return dk_malloc(static_cast<std::uint32_t>(bytes));
}

void dk_free(void** slot) noexcept {
    if (!slot || !*slot) return;
    auto& memory = portmaster::EnginePlatform::current().memory();
    memory.release({memory.encode(*slot)});
    *slot = nullptr;
}

void* dk_realloc(void* ptr, std::uint32_t size) noexcept {
    if (!ptr) return dk_malloc(size);
    if (!size) {
        dk_free(&ptr);
        return nullptr;
    }
    auto& memory = portmaster::EnginePlatform::current().memory();
    const auto bytes = memory.allocation_size({memory.encode(ptr)});
    auto* next = dk_malloc(size);
    if (!next) return nullptr;
    std::memcpy(next, ptr, (std::min)(bytes, std::size_t{size}));
    dk_free(&ptr);
    return next;
}

char* dk_strdup(const char* text) noexcept {
    const auto size = std::strlen(text) + 1;
    if (size > std::numeric_limits<std::uint32_t>::max()) return nullptr;
    auto* result = static_cast<char*>(dk_malloc(static_cast<std::uint32_t>(size)));
    if (result) std::memcpy(result, text, size);
    return result;
}

} // namespace dk
