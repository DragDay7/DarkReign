#include "core/sortlist.h"

#include "core/nrutil.h"

#include <bit>

namespace dk {
namespace {

std::int32_t previous(std::int32_t value) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value) - 1U);
}

// FCOM, not FUCOM: an unordered key sets C0 and takes the lower branch.
bool lower_or_unordered(double lhs, double rhs) {
    return !(lhs >= rhs);
}

} // namespace

// 0x0047CF50
SORTLIST* Sortlist_New(std::int32_t capacity) {
    auto* list = static_cast<SORTLIST*>(dk_malloc(sizeof(SORTLIST)));
    list->entries = NR_Ptr_Vector(0, previous(capacity));
    list->count = 0;
    list->capacity = capacity;
    for (std::int32_t i = 0; i < capacity; ++i) list->entries[i] = nullptr;
    return list;
}

// 0x0047CF90
void Sortlist_Delete(SORTLIST* list) {
    for (std::int32_t i = 0; i < list->count; ++i) {
        void* entry = list->entries[i];
        dk_free(&entry);
    }
    NR_Free_Ptr_Vector(list->entries, 0, previous(list->count));
    void* storage = list;
    dk_free(&storage);
}

// 0x0047CFF0
int Sortlist_Add_Data(SORTLIST* list, void* data, double key) {
    if (list->count >= list->capacity) return -1;

    auto* entry = static_cast<SORTLIST_ENTRY*>(dk_malloc(sizeof(SORTLIST_ENTRY)));
    entry->key = key;
    entry->data = data;
    const auto count = list->count;
    std::int32_t low = 0;
    std::int32_t high = previous(count);
    while (high >= low) {
        const auto sum = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(low) +
                                                      static_cast<std::uint32_t>(high));
        const auto mid = sum / 2;
        if (lower_or_unordered(key, static_cast<SORTLIST_ENTRY*>(list->entries[mid])->key)) high = mid - 1;
        else low = mid + 1;
    }
    for (auto i = count; i > low; --i) list->entries[i] = list->entries[i - 1];
    list->entries[low] = entry;
    ++list->count;
    return 0;
}

// 0x0047D0A0
std::int32_t Sortlist_Trash_Data(SORTLIST* list, std::int32_t index) {
    void* entry = list->entries[index];
    dk_free(&entry);
    list->entries[index] = nullptr;
    // Native 0047D0D2 shifts through the former last slot, reading its successor.
    while (index < list->count) {
        list->entries[index] = list->entries[index + 1];
        ++index;
    }
    list->count = previous(list->count);
    return list->count;
}

// 0x0047D100
void* Sortlist_Return_Data_By_Number(const SORTLIST* list, std::int32_t index) {
    return static_cast<SORTLIST_ENTRY*>(list->entries[index])->data;
}

} // namespace dk
