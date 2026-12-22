#include "net/net_compat.h"

#include "core/dk_structs.h"
#include "core/dk_data.h"

#include <bit>
#include <climits>
#include <cstring>
#include <iomanip>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace dk::net_compat {
namespace {

static_assert(CHAR_BIT == 8);

class Crc {
public:
    void Byte(std::uint8_t value) noexcept {
        crc_ ^= static_cast<std::uint32_t>(value) << 24;
        for (int bit = 0; bit != 8; ++bit)
            crc_ = (crc_ << 1) ^ ((crc_ & 0x80000000u) ? 0x04c11db7u : 0u);
    }

    template<class T>
    void Integer(T value) noexcept {
        auto bits = static_cast<std::make_unsigned_t<T>>(value);
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            Byte(static_cast<std::uint8_t>(bits));
            if constexpr (sizeof(T) > 1) bits = static_cast<decltype(bits)>(bits >> 8);
        }
    }

    void Raw(std::string_view text) noexcept {
        for (const char c : text) Byte(static_cast<std::uint8_t>(c));
    }

    void Sized(std::string_view text) noexcept {
        Integer(static_cast<std::uint32_t>(text.size()));
        Raw(text);
    }

    void Text(const char* text) noexcept {
        Byte(text != nullptr);
        if (text) Sized(text);
    }

    template<class T>
    void Value(const T& value) noexcept {
        if constexpr (std::is_integral_v<T>) Integer(value);
        else if constexpr (std::is_same_v<T, float>) Integer(std::bit_cast<std::uint32_t>(value));
        else if constexpr (std::is_same_v<T, double>) Integer(std::bit_cast<std::uint64_t>(value));
        else if constexpr (std::is_same_v<T, const char*>) Text(value);
        else static_assert(!std::is_same_v<T, T>, "missing typed multiplayer data serializer");
    }

    template<class T, std::size_t N>
    void Value(const std::array<T, N>& values) noexcept {
        Integer(static_cast<std::uint32_t>(N));
        for (const auto& value : values) Value(value);
    }
    template<class T, std::size_t N>
    void Value(const T (&values)[N]) noexcept {
        Integer(static_cast<std::uint32_t>(N));
        for (const auto& value : values) Value(value);
    }

    void Value(const original_data::RadarConstants& r) noexcept {
        Value(r.initial_angle); Value(r.positive_initial_angle); Value(r.angle_step); Value(r.angle_limit);
        Value(r.zero); Value(r.period); Value(r.scale); Value(r.reciprocal);
    }
    void Value(const original_data::LogCategory& r) noexcept { Text(r.key); Value(r.mask); }
    void Value(const original_data::IgiBitmapRecord& r) noexcept {
        Text(r.name); Value(r.width); Value(r.height); Value(r.other);
    }
    void Value(const original_data::SaveType& r) noexcept {
        Text(r.name); Value(r.stride); Value(r.written); Value(r.read);
    }
    void Value(const original_data::VideoRect& r) noexcept {
        Value(r.left); Value(r.top); Value(r.right); Value(r.bottom);
    }
    void Value(const PATH_POINT& r) noexcept { Value(r.x); Value(r.y); }
    void Value(const original_data::PathDirection& r) noexcept { Value(r.dx); Value(r.dy); }

    std::uint32_t Result() const noexcept { return ~crc_; }

private:
    std::uint32_t crc_ = UINT32_MAX;
};

struct Inventory {
    Crc crc;
    std::ostream* details;

    void Print(std::string_view name, Crc field) {
        *details << name << ' ' << std::hex << std::setfill('0') << std::setw(8) << field.Result() << '\n';
    }

    template<class T>
    void Table(std::string_view name, const T& value) {
        crc.Sized(name);
        crc.Value(value);
        if (details) {
            Crc field;
            field.Value(value);
            Print(name, field);
        }
    }

    void String(std::string_view name, const char* value) {
        crc.Sized(name);
        crc.Text(value);
        if (details) {
            Crc field;
            field.Text(value);
            Print(name, field);
        }
    }
};

#define MP_COUNTS(table_count, string_count) constexpr std::uint32_t records = table_count + string_count;
#define MP_TABLE(name)
#define MP_BEGIN_STRINGS(index) void Strings##index(Inventory& inventory) {
#define MP_STRING(name) inventory.String(#name, original_data::name);
#define MP_END_STRINGS(index) }
#include "mp_tables.inc"
#undef MP_END_STRINGS
#undef MP_STRING
#undef MP_BEGIN_STRINGS
#undef MP_TABLE
#undef MP_COUNTS

std::uint32_t Tables(std::ostream* details = nullptr) {
#ifdef DARKREIGN_RUNTIME_DATA
    // Both are populated by the decoder; pre-main runtime storage is zeroed.
    if (!original_data::order_names[0] || !original_data::crc32_table[1])
        throw std::logic_error("multiplayer compatibility data was not decoded");
#endif
    Inventory inventory{{}, details};
    inventory.crc.Raw("DRTABLE1");
    inventory.crc.Integer(records);
#define MP_COUNTS(table_count, string_count)
#define MP_TABLE(name) inventory.Table(#name, original_data::name);
#define MP_BEGIN_STRINGS(index) Strings##index(inventory);
#define MP_STRING(name)
#define MP_END_STRINGS(index)
#include "mp_tables.inc"
#undef MP_END_STRINGS
#undef MP_STRING
#undef MP_BEGIN_STRINGS
#undef MP_TABLE
#undef MP_COUNTS
    return inventory.crc.Result();
}

std::uint32_t Combined(std::uint32_t revision, std::uint32_t tables) noexcept {
    Crc value;
    value.Raw("DRMP");
    value.Integer(revision);
    value.Integer(tables);
    return value.Result();
}

std::optional<Fingerprint> cached;

} // namespace

std::uint32_t RecordCount() noexcept { return records; }

Fingerprint Compute(std::uint32_t revision) {
    const auto tables = Tables();
    return {tables, Combined(revision, tables)};
}

void Initialize() { cached = Compute(kRevision); }

const Fingerprint& Current() {
    if (!cached) {
#ifdef DARKREIGN_RUNTIME_DATA
        throw std::logic_error("multiplayer compatibility fingerprint was not initialized");
#else
        Initialize();
#endif
    }
    return *cached;
}

void DumpDigests(std::ostream& output) { Tables(&output); }

bool TestEncoding() {
    Crc crc;
    crc.Raw("123456789");
    if (crc.Result() != 0xfc891918u) return false;
    char first[] = "sample", relocated[] = "sample";
    original_data::LogCategory category{first, 7};
    original_data::LogCategory moved{relocated, 7};
    const auto pad_begin = offsetof(original_data::LogCategory, mask) + sizeof(moved.mask);
    std::memset(reinterpret_cast<unsigned char*>(&moved) + pad_begin, 0xA5, sizeof(moved) - pad_begin);
    auto digest = [](float scalar, const original_data::LogCategory& layout, const char* named, int initial) {
        Inventory fixture{{}, nullptr};
        fixture.Table("numeric", scalar);
        fixture.Table("special", layout);
        fixture.Table("mutable_initial", initial);
        fixture.String("str_00000000", named);
        return fixture.crc.Result();
    };
    const auto stock = digest(0.5f, category, first, 9);
    if (stock != digest(0.5f, moved, relocated, 9)) return false;
    if (stock == digest(0.75f, moved, relocated, 9) ||
        stock == digest(0.5f, moved, relocated, 0) ||
        stock == digest(0.5f, moved, "other name", 9)) return false;
    ++moved.mask;
    if (stock == digest(0.5f, moved, relocated, 9)) return false;
    --moved.mask;
    moved.key = nullptr;
    const auto null_text = digest(0.5f, moved, relocated, 9);
    moved.key = "";
    return stock != null_text && null_text != digest(0.5f, moved, relocated, 9) &&
           Combined(1, stock) != Combined(2, stock);
}

} // namespace dk::net_compat
