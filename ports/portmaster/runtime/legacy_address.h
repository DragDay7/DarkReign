#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <type_traits>

namespace dk::portmaster {

using LegacyWord = std::uint32_t;
inline constexpr std::size_t legacy_word_bytes = 4;
inline constexpr LegacyWord save_tag = 0xF0000000U;

template<class T>
struct LegacyRef {
    LegacyWord value{};
    explicit operator bool() const { return value != 0; }
    bool operator==(const LegacyRef&) const = default;
};
static_assert(sizeof(LegacyRef<void>) == legacy_word_bytes);
static_assert(std::is_trivially_copyable_v<LegacyRef<void>>);

LegacyWord load_word(const void* bytes) noexcept;
void store_word(void* bytes, LegacyWord word) noexcept;

// Original data VAs and engine heap references use disjoint ranges. Heap IDs
// are not reused, so a freed block cannot resolve to an unrelated later one.
class LegacyAddressSpace {
public:
    LegacyAddressSpace(LegacyWord image_begin, std::span<std::byte> image);
    LegacyAddressSpace(const LegacyAddressSpace&) = delete;
    LegacyAddressSpace& operator=(const LegacyAddressSpace&) = delete;

    LegacyRef<void> allocate(std::size_t bytes);
    std::size_t allocation_size(LegacyRef<void> allocation) const;
    void release(LegacyRef<void> allocation);
    LegacyWord encode(const void* host) const;
    std::byte* resolve(LegacyWord address, std::size_t bytes) const;
    LegacyWord offset(LegacyWord address, std::ptrdiff_t delta) const;

    template<class T>
    LegacyRef<T> reference(T* host) const { return {encode(host)}; }

    template<class T>
    T* get(LegacyRef<T> ref) const {
        static_assert(!std::is_void_v<T> && !std::is_function_v<T>);
        const auto location = resolve(ref.value, sizeof(T));
        if (location && reinterpret_cast<std::uintptr_t>(location) % alignof(T) != 0)
            throw std::invalid_argument("Unaligned typed legacy reference");
        return reinterpret_cast<T*>(location);
    }

private:
    struct Block {
        std::unique_ptr<std::byte[]> data;
        std::size_t size;
    };
    struct View {
        LegacyWord start;
        std::span<std::byte> bytes;
    };
    View find(LegacyWord address) const;

    static constexpr LegacyWord heap_begin = 0x10000000U;
    LegacyWord image_begin_;
    std::span<std::byte> image_;
    LegacyWord next_ = heap_begin;
    std::map<LegacyWord, Block> blocks_;
    std::map<std::uintptr_t, LegacyWord> by_host_;
};

// Each declared callback signature has its own table. The word in a legacy
// slot is an ID, never a native function address or jump into the PE.
template<class Function>
class NativeFunctions {
    static_assert(std::is_pointer_v<Function> && std::is_function_v<std::remove_pointer_t<Function>>);
public:
    void bind(LegacyWord id, Function function) {
        if (!id || !function || !functions_.emplace(id, function).second)
            throw std::invalid_argument("Invalid or duplicate native callback ID");
    }
    Function lookup(LegacyWord id) const {
        const auto entry = functions_.find(id);
        if (entry == functions_.end()) throw std::out_of_range("Unbound native callback ID");
        return entry->second;
    }
    Function slot(std::span<const std::byte> table, std::size_t offset) const {
        if (offset % legacy_word_bytes != 0 || offset > table.size() ||
            table.size() - offset < legacy_word_bytes)
            throw std::out_of_range("Invalid legacy virtual-table slot");
        return lookup(load_word(table.data() + offset));
    }

private:
    std::map<LegacyWord, Function> functions_;
};

template<class T>
struct NativeHandle {
    LegacyWord value{};
    bool operator==(const NativeHandle&) const = default;
};
static_assert(sizeof(NativeHandle<void>) == legacy_word_bytes);

// Keep ownership and destruction of external objects in the native domain.
// Handles cannot be resolved through the engine data address space.
template<class T, class Deleter = std::default_delete<T>>
class NativeHandles {
public:
    NativeHandle<T> add(std::unique_ptr<T, Deleter> object) {
        if (!object) return {};
        if (!next_) throw std::overflow_error("Native handle IDs exhausted");
        const auto id = next_;
        objects_.emplace(id, std::move(object));
        ++next_;
        return {id};
    }
    T* get(NativeHandle<T> handle) const {
        return handle.value ? objects_.at(handle.value).get() : nullptr;
    }
    void remove(NativeHandle<T> handle) {
        if (handle.value && !objects_.erase(handle.value))
            throw std::out_of_range("Native handle is not live");
    }

private:
    LegacyWord next_ = 1;
    std::map<LegacyWord, std::unique_ptr<T, Deleter>> objects_;
};

} // namespace dk::portmaster
