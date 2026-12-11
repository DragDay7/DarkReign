#include "save/saveptr.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/tlog.h"

#include "platform/dk_platform.h"

#include <bit>
#include <cstdint>
#include <cstring>

namespace dk {
namespace {

std::uint32_t remaining_storage{};
inline auto& remaining() noexcept { return remaining_storage; }
SAVE_PTR_PAGE* current_storage{};
inline auto& current() noexcept { return current_storage; }
std::uint32_t byte_count_storage{};
inline auto& byte_count() noexcept { return byte_count_storage; }
std::int32_t field_count_storage{};
inline auto& field_count() noexcept { return field_count_storage; }
std::uint32_t page_count_storage{};
inline auto& page_count() noexcept { return page_count_storage; }
std::uint32_t collisions_storage{};
inline auto& collisions() noexcept { return collisions_storage; }
SAVE_PTR_PAGE* head_storage{};
inline auto& head() noexcept { return head_storage; }
SAVE_PTR_PAGE* tail_storage{};
inline auto& tail() noexcept { return tail_storage; }
std::uint32_t field_index_storage{};
inline auto& field_index() noexcept { return field_index_storage; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }


template<class... Args>
void trace(int level, int line, const char* file, const char* format, Args... args) {
    trace_file() = file;
    trace_line() = line;
    ::dk::tlog(level, format, args...);
}

} // namespace

void** SavePtr_First() {
    remaining() = static_cast<std::uint32_t>(field_count());
    if (!remaining()) return nullptr;
    field_index() = 0;
    --remaining();
    current() = head();
    if (!current()) return nullptr;
    field_index() = 1;
    return current()->fields;
}

void** SavePtr_Next() {
    if (!remaining()) return nullptr;
    --remaining();
    if (field_index() == 256) {
        auto* page = current()->next;
        field_index() = 0;
        current() = page;
    }
    return current() ? &current()->fields[field_index()++] : nullptr;
}

void SavePtr_Init() {
    head() = nullptr;
    tail() = nullptr;
    field_count() = 0;
    page_count() = 0;
    byte_count() = 0;
    collisions() = 0;
}

void SavePtr_Shutdown() {
    while (auto* page = head()) {
        head() = page->next;
        --page_count();
        void* allocation = page;
        dk_free(&allocation);
    }
    if (page_count()) trace(1, 0x48, original_data::str_005D1740, original_data::str_005D1764, field_count());
}

void SavePtr_Add(void* const* field) {
    const int slot = field_count() % 256;
    SAVE_PTR_PAGE* page;
    if (slot == 0) {
        page = static_cast<SAVE_PTR_PAGE*>(dk_malloc(sizeof(SAVE_PTR_PAGE)));
        if (!page) {
            ::dk::Debug_Assert(
                0x55, original_data::str_005D1790, original_data::str_005D178C);
        }
        *page = {};
        if (tail()) tail()->next = page;
        else head() = page;
        tail() = page;
        ++page_count();
        byte_count() += sizeof(SAVE_PTR_PAGE);
    } else {
        page = tail();
    }
    page->fields[slot] = *field;
    field_count() = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(field_count()) + 1U);
}

void SavePtr_Stats() {
    trace(0x80, 0x6E, original_data::str_005D17B4, original_data::str_005D17D8, static_cast<std::uint32_t>(field_count()), page_count(), byte_count());
    if (collisions()) trace(1, 0x70, original_data::str_005D17F4, original_data::str_005D1818, collisions());
}

} // namespace dk
