#include "ui/shell_chunks.h"

#include "core/dk_structs.h"

#include <bit>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#include <algorithm>
#include <filesystem>
#include <limits>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace dk {


#pragma pack(push, 1)
struct SHELL_CHUNK_INDEX {
    char name[12];
    std::uint32_t type;
    std::uint32_t reserved;
    std::uint32_t offset;
    std::uint32_t packed_size;
    std::uint32_t size;
};
#pragma pack(pop)
static_assert(sizeof(SHELL_CHUNK_INDEX) == 0x20);
static_assert(offsetof(SHELL_CHUNK_INDEX, type) == 0xC);
static_assert(offsetof(SHELL_CHUNK_INDEX, offset) == 0x14);
static_assert(offsetof(SHELL_CHUNK_INDEX, packed_size) == 0x18);
static_assert(offsetof(SHELL_CHUNK_INDEX, size) == 0x1C);

namespace {

SHELL_CHUNK_FILE index_file_storage{};
inline auto& index_file() noexcept { return index_file_storage; }
SHELL_CHUNK_FILE data_file_storage{};
inline auto& data_file() noexcept { return data_file_storage; }
#ifdef _WIN32
static_assert(sizeof(WIN32_FIND_DATAA) == 0x140 && offsetof(WIN32_FIND_DATAA, cFileName) == 0x2C);

void close_file(SHELL_CHUNK_FILE* file) {
    if (!file->bytes) return;
    ::UnmapViewOfFile(file->bytes);
    const auto close = &::CloseHandle;
    close(file->mapping);
    close(file->file);
    file->bytes = nullptr;
}

int open_file(SHELL_CHUNK_FILE* file, const char* filename) {
    file->bytes = nullptr;
    file->file = ::CreateFileA(
        filename, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file->file == INVALID_HANDLE_VALUE) return 0;
    file->size = ::GetFileSize(file->file, nullptr);
    file->mapping = ::CreateFileMappingA(
        file->file, nullptr, PAGE_READONLY, 0, file->size, nullptr);
    const auto close = &::CloseHandle;
    if (file->mapping) {
        file->bytes = static_cast<std::uint8_t*>(
            ::MapViewOfFile(file->mapping, FILE_MAP_READ, 0, 0, file->size));
        if (file->bytes) return 1;
        close(file->mapping);
    }
    close(file->file);
    return 0;
}
#else
void close_file(SHELL_CHUNK_FILE* file) {
    if (file->bytes) munmap(file->bytes, file->size);
    *file = {};
}

int open_file(SHELL_CHUNK_FILE* file, const char* filename) {
    *file = {};
    const auto path = posix::ResolveAssetPath(filename, false);
    auto* stream = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if (!stream) return 0;
    const int fd = fileno(stream);
    struct stat status{};
    void* bytes = MAP_FAILED;
    if (fstat(fd, &status) == 0 && status.st_size > 0 &&
        static_cast<std::uintmax_t>(status.st_size) <= std::numeric_limits<std::uint32_t>::max()) {
        bytes = mmap(nullptr, static_cast<std::size_t>(status.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    }
    std::fclose(stream);
    if (bytes == MAP_FAILED) return 0;
    file->bytes = static_cast<std::uint8_t*>(bytes);
    file->size = static_cast<std::uint32_t>(status.st_size);
    return 1;
}
#endif

std::uint32_t word(const void* bytes) {
    std::uint32_t value{};
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

const SHELL_CHUNK_INDEX* find_index(const char* name, std::uint32_t type) {
    auto* base = index_file().bytes;
    if (!base) return nullptr;
    const auto count = word(base + 8);
    const auto* entries = reinterpret_cast<const SHELL_CHUNK_INDEX*>(base + 0xC);
    for (std::uint32_t i = 0; i < count; ++i) {
        if (entries[i].type == type && std::strcmp(name, entries[i].name) == 0) {
            return reinterpret_cast<const SHELL_CHUNK_INDEX*>(index_file().bytes + 0xC) + i;
        }
    }
    return nullptr;
}

int decompress(const std::uint8_t* source, std::uint32_t length, std::uint8_t* destination) {
    const auto* end = source + length;
    auto* out = destination;
    unsigned control = 1;
    while (source != end) {
        if (control == 1) control = *source++ | 0x100U;
        if (control & 1U) {
            *out++ = *source++;
        } else {
            const unsigned low = *source++;
            const unsigned high = *source++;
            const int offset = std::bit_cast<int>(0xFFFFF000U | (high << 8) | low);
            const auto* prior = out + offset;
            for (unsigned count = 3 + (high >> 4); count; --count) *out++ = *prior++;
        }
        control >>= 1;
    }
    return static_cast<int>(out - destination);
}

} // namespace

void chunkFileClose(SHELL_CHUNK_FILE* file) {
    close_file(file);
}

int chunkFileOpen(SHELL_CHUNK_FILE* file, const char* filename) {
    return open_file(file, filename);
}

void chunkStartup(const char* filename) {
    char path[256]{};
    std::memcpy(path, filename, std::strlen(filename) + 1);
    open_file(&index_file(), path);
    path[std::strlen(path) - 1] = 'd';
    open_file(&data_file(), path);
}

void chunkShutdown() {
    close_file(&index_file());
    close_file(&data_file());
}

const SHELL_CHUNK_INDEX* chunkFindIndex(const char* name, std::uint32_t type) {
    return find_index(name, type);
}

int chunkLziiiDecompress(const std::uint8_t* source, std::uint32_t length, std::uint8_t* destination) {
    return decompress(source, length, destination);
}

void* chunkLoad(const char* name, std::uint32_t type, void* destination) {
    const auto* entry = find_index(name, type);
    if (!entry) return nullptr;
    if (!destination) destination = dk_malloc(entry->size);
    if (!destination) return nullptr;
    decompress(data_file().bytes + entry->offset, entry->packed_size, static_cast<std::uint8_t*>(destination));
    return destination;
}

const void* chunkFind(const void* container, std::uint32_t type) {
    if (!container) return nullptr;
    const auto* base = static_cast<const std::uint8_t*>(container);
    const auto* end = base + word(base + 4);
    for (auto* entry = base + 8; entry < end; entry += word(entry + 4)) {
        if (word(entry) == type) return entry;
    }
    return nullptr;
}

void chunkEnumDirectory(ShellDirectoryCallback callback, const char* pattern, void* context, std::uintptr_t argument) {
#ifdef _WIN32
    WIN32_FIND_DATAA data{};
    const auto handle = ::FindFirstFileA(pattern, &data);
    if (handle == INVALID_HANDLE_VALUE) return;
    do {
        callback(data.cFileName, context, static_cast<int>(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY), argument);
    } while (::FindNextFileA(handle, &data));
    ::FindClose(handle);
#else
    std::string normalized(pattern);
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    const std::filesystem::path wildcard(normalized);
    const auto directory = wildcard.has_parent_path() ? wildcard.parent_path().string() : ".";
    for (const auto& name : dk_find_files(directory.c_str(), wildcard.filename().c_str())) {
        const auto path = posix::ResolveAssetPath((std::filesystem::path(directory) / name).c_str(), false);
        std::error_code error;
        const int flags = std::filesystem::is_directory(path, error) ? 0x10 : 0;
        callback(name.c_str(), context, flags, argument);
    }
#endif
}

} // namespace dk
