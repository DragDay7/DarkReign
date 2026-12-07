#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace dk {

namespace save_archive_detail {
template<class T> inline constinit char type_token{};
}

class SaveWriter {
public:
    static constexpr std::uint32_t version = 1;
    explicit SaveWriter(std::uint32_t edition_flags);

    void write_u8(std::uint8_t value);
    void write_u16(std::uint16_t value);
    void write_i32(std::int32_t value);
    void write_u32(std::uint32_t value);
    void write_f32(float value);
    void write_f64(double value);
    void write_bytes(std::span<const std::byte> bytes);
    void write_string(std::string_view value);

    // Register the graph in traversal order before writing object payloads.
    template<class T>
    std::uint32_t register_object(std::uint32_t tag, const T* object) {
        return register_address(tag, object, &save_archive_detail::type_token<T>);
    }

    template<class T>
    void write_ref(const T* object) {
        write_reference(object, &save_archive_detail::type_token<T>);
    }

    bool good() const noexcept { return good_; }
    std::span<const std::byte> bytes() const noexcept { return bytes_; }

private:
    struct ObjectKey {
        const void* address;
        const void* type;
        bool operator==(const ObjectKey&) const = default;
    };

    struct ObjectHash {
        std::size_t operator()(const ObjectKey& object) const noexcept {
            const auto hash = std::hash<const void*>{};
            return hash(object.address) ^ (hash(object.type) << 1U);
        }
    };

    struct Object {
        std::uint32_t id;
        std::uint32_t tag;
    };

    std::uint32_t register_address(std::uint32_t tag, const void* object, const void* type);
    void write_reference(const void* object, const void* type);

    std::vector<std::byte> bytes_;
    std::unordered_map<ObjectKey, Object, ObjectHash> objects_;
    bool good_{true};
};

class SaveReader {
public:
    explicit SaveReader(std::span<const std::byte> bytes);

    std::uint8_t read_u8();
    std::uint16_t read_u16();
    std::int32_t read_i32();
    std::uint32_t read_u32();
    float read_f32();
    double read_f64();
    bool read_bytes(std::span<std::byte> output);
    std::string read_string();

    template<class T>
    bool register_object(std::uint32_t tag, std::uint32_t id, T* object) {
        static_assert(!std::is_const_v<T>);
        return register_address(tag, id, object, &save_archive_detail::type_token<T>);
    }

    // The destination and all registered objects must remain at stable addresses
    // through resolution. Pass an expected tag when several tags share a C++ type.
    template<class T>
    void read_ref(T*& destination) {
        read_ref_impl(destination, false, 0);
    }

    template<class T>
    void read_ref(T*& destination, std::uint32_t expected_tag) {
        read_ref_impl(destination, true, expected_tag);
    }

    bool resolve_refs();
    bool good() const noexcept { return good_; }
    bool at_end() const noexcept { return good_ && remaining_.empty(); }
    std::size_t remaining_bytes() const noexcept { return remaining_.size(); }
    std::uint32_t edition_flags() const noexcept { return edition_flags_; }

private:
    struct Object {
        std::uint32_t tag;
        void* address;
        const void* type;
    };

    struct Fixup {
        std::uint32_t id;
        const void* type;
        bool check_tag;
        std::uint32_t tag;
        void* destination;
        void (*assign)(void*, void*);
    };

    template<class T>
    void read_ref_impl(T*& destination, bool check_tag, std::uint32_t tag) {
        const auto id = read_u32();
        if (good_) {
            fixups_.push_back({id, &save_archive_detail::type_token<std::remove_const_t<T>>,
                check_tag, tag, &destination, [](void* field, void* object) {
                    *static_cast<T**>(field) = static_cast<T*>(object);
                }});
        }
    }

    bool register_address(std::uint32_t tag, std::uint32_t id, void* object, const void* type);
    std::span<const std::byte> take(std::size_t count);

    std::span<const std::byte> remaining_;
    std::unordered_map<std::uint32_t, Object> objects_;
    std::vector<Fixup> fixups_;
    std::uint32_t edition_flags_{};
    bool good_{true};
};

} // namespace dk
