#pragma once

#include "startup_image.h"

#include <any>
#include <chrono>
#include <cstdio>
#include <map>
#include <typeindex>
#include <vector>

namespace dk::portmaster {

struct CloseFile {
    void operator()(std::FILE* file) const noexcept { std::fclose(file); }
};

// One simulation owns the legacy image and platform objects. File handles
// and native callback identities never reside in the engine address space.
class EnginePlatform {
public:
    explicit EnginePlatform(const std::filesystem::path& gamedata);
    ~EnginePlatform();
    EnginePlatform(const EnginePlatform&) = delete;
    EnginePlatform& operator=(const EnginePlatform&) = delete;

    static EnginePlatform& current() noexcept;
    LegacyAddressSpace& memory() noexcept { return image_.addresses(); }
    const std::filesystem::path& gamedata() const noexcept { return root_; }
    std::filesystem::path save_directory() const;
    std::uint32_t milliseconds() const noexcept;
    std::FILE* open_asset_stream(const char* path);
    void close_asset_stream(std::FILE* file) noexcept;
    std::FILE* open_save_stream(const char* path, bool create);
    bool remove_save(const char* path);
    bool close_save_stream(std::FILE* file) noexcept;
    void discard_save_stream(std::FILE* file) noexcept;
    NativeHandle<std::FILE> file_handle(std::FILE* file) const noexcept;
    std::FILE* file(NativeHandle<std::FILE> handle) const noexcept;

    template<class Function>
    void bind(LegacyWord va, Function function) {
        static_assert(std::is_pointer_v<Function> && std::is_function_v<std::remove_pointer_t<Function>>);
        if (!function || !bindings_.emplace(std::pair{va, std::type_index(typeid(Function))}, function).second)
            throw std::logic_error("Invalid duplicate engine binding");
    }

    template<class Function>
    Function find_function(LegacyWord va) const noexcept {
        const auto entry = bindings_.find({va, std::type_index(typeid(Function))});
        if (entry != bindings_.end()) {
            if (const auto* function = std::any_cast<Function>(&entry->second)) return *function;
        }
        return nullptr;
    }

    template<class Function>
    Function resolve_function(LegacyWord va) noexcept {
        if (const auto function = find_function<Function>(va)) return function;
        std::fprintf(stderr, "Unbound translated engine call at 0x%08x (%s)\n", va, typeid(Function).name());
        std::abort();
    }

    template<class Function>
    LegacyWord register_callback(Function function) {
        static_assert(std::is_pointer_v<Function> && std::is_function_v<std::remove_pointer_t<Function>>);
        if (!function) return 0;
        for (std::size_t i = 0; i < callbacks_.size(); ++i)
            if (const auto* entry = std::any_cast<Function>(&callbacks_[i]); entry && *entry == function)
                return static_cast<LegacyWord>(i + 1);
        if (callbacks_.size() == UINT32_MAX) throw std::overflow_error("Native callback IDs exhausted");
        callbacks_.emplace_back(function);
        return static_cast<LegacyWord>(callbacks_.size());
    }

    template<class Function>
    Function resolve_callback(LegacyWord id) {
        if (!id) return nullptr;
        if (id <= callbacks_.size()) {
            if (const auto* entry = std::any_cast<Function>(&callbacks_[id - 1])) return *entry;
        }
        throw std::out_of_range("Invalid native callback ID or signature");
    }

private:
    struct PendingSave;
    std::FILE* adopt_stream(int descriptor, const char* mode);
    StartupImage image_;
    std::filesystem::path root_;
    std::chrono::steady_clock::time_point epoch_ = std::chrono::steady_clock::now();
    NativeHandles<std::FILE, CloseFile> files_;
    std::map<std::FILE*, NativeHandle<std::FILE>> file_ids_;
    std::map<std::FILE*, std::unique_ptr<PendingSave>> pending_saves_;
    std::map<std::pair<LegacyWord, std::type_index>, std::any> bindings_;
    std::vector<std::any> callbacks_;
};

template<class Function>
class CallbackRef {
public:
    CallbackRef() = default;
    CallbackRef(Function function) { *this = function; }
    CallbackRef& operator=(Function function) {
        store_word(word_, function ? EnginePlatform::current().register_callback(function) : 0);
        return *this;
    }
    operator Function() const {
        const auto id = load_word(word_);
        return id ? EnginePlatform::current().resolve_callback<Function>(id) : nullptr;
    }
private:
    std::byte word_[4]{};
};
static_assert(sizeof(CallbackRef<void (*)()>) == 4);
static_assert(std::is_trivially_copyable_v<CallbackRef<void (*)()>>);

template<class T>
class EngineRef {
public:
    static_assert(!std::is_function_v<T>);
    EngineRef() = default;
    EngineRef(std::nullptr_t) noexcept {}
    EngineRef(T* ptr) noexcept { *this = ptr; }
    EngineRef& operator=(T* ptr) noexcept {
        store_word(value_, ptr ? EnginePlatform::current().memory().encode(ptr) : 0);
        return *this;
    }
    T* get() const noexcept {
        const auto reference = load_word(value_);
        if (!reference) return nullptr;
        if constexpr (std::is_void_v<T>)
            return EnginePlatform::current().memory().resolve(reference, 1);
        else
            return EnginePlatform::current().memory().get(LegacyRef<T>{reference});
    }
    operator T*() const noexcept { return get(); }
    T* operator->() const noexcept { return get(); }
    template<class U = T> requires (!std::is_void_v<U>)
    U& operator[](std::size_t index) const noexcept {
        const auto word = load_word(value_);
        if (!word || index > static_cast<std::size_t>(PTRDIFF_MAX) / sizeof(U)) std::abort();
        const auto& memory = EnginePlatform::current().memory();
        return *memory.get(LegacyRef<U>{memory.offset(word, static_cast<std::ptrdiff_t>(index * sizeof(U)))});
    }
    explicit operator bool() const noexcept { return load_word(value_) != 0; }

private:
    std::byte value_[4]{};
};
static_assert(sizeof(EngineRef<void>) == 4);
static_assert(std::is_trivially_copyable_v<EngineRef<void>>);

class FileRef {
public:
    FileRef() = default;
    FileRef(std::nullptr_t) noexcept {}
    FileRef(std::FILE* file) noexcept { *this = file; }
    FileRef& operator=(std::FILE* file) noexcept {
        store_word(handle_, file ? EnginePlatform::current().file_handle(file).value : 0);
        return *this;
    }
    std::FILE* get() const noexcept {
        const auto id = load_word(handle_);
        return id ? EnginePlatform::current().file({id}) : nullptr;
    }
    operator std::FILE*() const noexcept { return get(); }
private:
    std::byte handle_[4]{};
};
static_assert(sizeof(FileRef) == 4);
static_assert(std::is_trivially_copyable_v<FileRef>);

} // namespace dk::portmaster
