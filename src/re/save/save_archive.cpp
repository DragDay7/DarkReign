#include "save/save_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>

namespace dk {
namespace {

constexpr std::array magic{std::byte{0x44}, std::byte{0x52}, std::byte{0x53}, std::byte{0x56}};
constexpr auto max_u32 = (std::numeric_limits<std::uint32_t>::max)();
static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);

} // namespace

SaveWriter::SaveWriter(std::uint32_t edition_flags) {
    write_bytes(magic);
    write_u32(version);
    write_u32(edition_flags);
}

void SaveWriter::write_u8(std::uint8_t value) {
    if (good_) bytes_.push_back(static_cast<std::byte>(value));
}

void SaveWriter::write_u16(std::uint16_t value) {
    write_u8(static_cast<std::uint8_t>(value));
    write_u8(static_cast<std::uint8_t>(value >> 8));
}

void SaveWriter::write_i32(std::int32_t value) { write_u32(std::bit_cast<std::uint32_t>(value)); }

void SaveWriter::write_u32(std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        write_u8(static_cast<std::uint8_t>(value >> shift));
}

void SaveWriter::write_f32(float value) { write_u32(std::bit_cast<std::uint32_t>(value)); }

void SaveWriter::write_f64(double value) {
    static_assert(std::numeric_limits<double>::is_iec559);
    const auto bits = std::bit_cast<std::uint64_t>(value);
    write_u32(static_cast<std::uint32_t>(bits));
    write_u32(static_cast<std::uint32_t>(bits >> 32));
}

void SaveWriter::write_bytes(std::span<const std::byte> bytes) {
    if (good_) bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
}

void SaveWriter::write_string(std::string_view value) {
    if (value.size() > max_u32) {
        good_ = false;
        return;
    }
    write_u32(static_cast<std::uint32_t>(value.size()));
    write_bytes(std::as_bytes(std::span{value.data(), value.size()}));
}

std::uint32_t SaveWriter::register_address(std::uint32_t tag, const void* object, const void* type) {
    if (!good_) return 0;
    const ObjectKey key{object, type};
    if (const auto found = objects_.find(key); found != objects_.end()) {
        if (found->second.tag == tag) return found->second.id;
        good_ = false;
        return 0;
    }
    if (!object || objects_.size() == max_u32) {
        good_ = false;
        return 0;
    }
    const auto id = static_cast<std::uint32_t>(objects_.size() + 1);
    objects_.emplace(key, Object{id, tag});
    return id;
}

void SaveWriter::write_reference(const void* object, const void* type) {
    if (!object) {
        write_u32(0);
        return;
    }
    const auto found = objects_.find(ObjectKey{object, type});
    if (found == objects_.end()) {
        good_ = false;
        return;
    }
    write_u32(found->second.id);
}

SaveReader::SaveReader(std::span<const std::byte> bytes) : remaining_(bytes) {
    const auto prefix = take(magic.size());
    if (!std::ranges::equal(prefix, magic) || read_u32() != SaveWriter::version) {
        good_ = false;
        return;
    }
    edition_flags_ = read_u32();
}

std::span<const std::byte> SaveReader::take(std::size_t count) {
    if (!good_ || count > remaining_.size()) {
        good_ = false;
        return {};
    }
    const auto result = remaining_.first(count);
    remaining_ = remaining_.subspan(count);
    return result;
}

std::uint8_t SaveReader::read_u8() {
    const auto value = take(1);
    return value.empty() ? 0 : std::to_integer<std::uint8_t>(value.front());
}

std::uint16_t SaveReader::read_u16() {
    const auto low = read_u8();
    const auto high = read_u8();
    return static_cast<std::uint16_t>(low | (high << 8));
}

std::uint32_t SaveReader::read_u32() {
    const auto data = take(4);
    std::uint32_t value{};
    unsigned shift{};
    for (auto byte : data) {
        value |= std::to_integer<std::uint32_t>(byte) << shift;
        shift += 8;
    }
    return value;
}

std::int32_t SaveReader::read_i32() { return std::bit_cast<std::int32_t>(read_u32()); }
float SaveReader::read_f32() { return std::bit_cast<float>(read_u32()); }
double SaveReader::read_f64() {
    const auto low = read_u32();
    const auto high = read_u32();
    return std::bit_cast<double>(low | (static_cast<std::uint64_t>(high) << 32));
}

bool SaveReader::read_bytes(std::span<std::byte> output) {
    const auto bytes = take(output.size());
    if (!good_) return false;
    std::ranges::copy(bytes, output.begin());
    return true;
}

std::string SaveReader::read_string() {
    const auto count = read_u32();
    const auto bytes = take(count);
    if (bytes.empty()) return {};
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

bool SaveReader::register_address(std::uint32_t tag, std::uint32_t id, void* object, const void* type) {
    good_ = good_ && id && object && objects_.emplace(id, Object{tag, object, type}).second;
    return good_;
}

bool SaveReader::resolve_refs() {
    if (!good_) return false;
    for (const auto& fixup : fixups_) {
        if (!fixup.id) continue;
        const auto found = objects_.find(fixup.id);
        if (found == objects_.end() || found->second.type != fixup.type ||
            (fixup.check_tag && found->second.tag != fixup.tag)) {
            good_ = false;
            return false;
        }
    }
    for (const auto& fixup : fixups_)
        fixup.assign(fixup.destination, fixup.id ? objects_.at(fixup.id).address : nullptr);
    fixups_.clear();
    return true;
}

} // namespace dk
