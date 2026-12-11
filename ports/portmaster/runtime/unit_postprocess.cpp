#include "sim/build.h"
#include "sim/part_type_record.h"
#include "core/tlog.h"
#include "sim/unitinit.h"
#include "sim/weapon_definition.h"

#include <cstring>
#include <stdexcept>
#include <string>

namespace dk {
namespace {
template<class T>
T read_field(const UNIT_TYPE& unit, std::size_t offset) {
    T value{};
    std::memcpy(&value, reinterpret_cast<const std::byte*>(&unit) + offset, sizeof(value));
    return value;
}

template<class T>
void write_field(UNIT_TYPE& unit, std::size_t offset, T value) {
    std::memcpy(reinterpret_cast<std::byte*>(&unit) + offset, &value, sizeof(value));
}

template<class T>
void link_type(UNIT_TYPE& unit, std::size_t offset, T* value) {
    auto& memory = portmaster::EnginePlatform::current().memory();
    write_field(unit, offset, value ? memory.encode(value) : portmaster::LegacyWord{});
}

const char* symbol_at(const UNIT_TYPE& unit, std::size_t offset) {
    const auto* symbol = reinterpret_cast<const char*>(&unit) + offset;
    if (!std::memchr(symbol, '\0', 64)) throw std::runtime_error("Unterminated linked unit definition symbol");
    return symbol;
}

UNIT_TYPE* require_unit(const char* symbol) {
    auto* target = Units_SymToTypePtr(symbol);
    if (!target) throw std::runtime_error(std::string("Missing linked unit definition: ") + symbol);
    return target;
}

unsigned part_capabilities(const UNIT_TYPE& unit) {
    unsigned capabilities = 0;
    if (unit.part_count < 0 || unit.part_count > static_cast<int>(std::size(unit.part_types)))
        throw std::runtime_error("Invalid unit definition part count");
    for (int p = 0; p < unit.part_count; ++p) {
        const auto* part = unit.part_types[p].get();
        if (!part || part->weapon_count < 0 || part->weapon_count > static_cast<int>(std::size(part->weapons)))
            throw std::runtime_error("Invalid unit part weapon count");
        for (int w = 0; w < part->weapon_count; ++w) {
            const auto* weapon = part->weapons[w].type.get();
            if (!weapon) throw std::runtime_error("Missing linked part weapon definition");
            if (weapon->field_D0) capabilities |= 0x02000000U;
            if (weapon->alternate_damage < 0 || weapon->offense.base < 0) capabilities |= 0x04000000U;
            if (weapon->ignore_line_if_visible) capabilities |= 0x08000000U;
        }
    }
    return capabilities;
}
} // namespace

void __fastcall Units_PostScenarioLoadProcessing() {
    for (int i = 0; i < Units_UnitTypeCount(); ++i) {
        auto& unit = *Units_GetTypePtr(i);
        unit.flags = (unit.flags & ~0x0E000000U) | part_capabilities(unit);
        if (unit.flags & 0x20000000U) {
            const auto* symbol = symbol_at(unit, 0xF10);
            auto* building = Build_SymbolToType(symbol);
            link_type(unit, 0xF50, building);
            if (!building) tlog(1, "Missing phase building definition [%s] for [%s]\n", symbol, unit.name);
        }
        if (read_field<int>(unit, 0xD98) == 1) {
            const auto* symbol = symbol_at(unit, 0xD9C);
            auto* other = require_unit(symbol);
            const auto mode = read_field<int>(*other, 0xD98);
            if (mode == 1 || mode == 2)
                throw std::runtime_error(std::string("Conflicting unit morph counterpart: ") + symbol);
            link_type(unit, 0xDDC, other);
            write_field(*other, 0xD98, 2);
            link_type(*other, 0xDDC, &unit);
        }
        if (unit.flags & 1U) link_type(unit, 0xE40, require_unit(symbol_at(unit, 0xE00)));
        if (unit.flags & 0x2000U) link_type(unit, 0xE94, require_unit(symbol_at(unit, 0xE54)));
        if (unit.flags & 0x8000U) link_type(unit, 0xEDC, require_unit(symbol_at(unit, 0xE9C)));
        const auto routes = read_field<int>(unit, 0x1B4);
        if (routes < 0 || routes > 20) throw std::runtime_error("Invalid unit resource route count");
        for (int j = 0; j < routes; ++j) {
            const auto route = 0x1B8U + static_cast<unsigned>(j) * 0x8CU;
            link_type(unit, route + 0x80U, Build_SymbolToType(symbol_at(unit, route)));
            link_type(unit, route + 0x84U, Build_SymbolToType(symbol_at(unit, route + 0x40U)));
        }
    }
}
} // namespace dk
