#include "render/hlthexpl.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"


namespace dk {
namespace {

inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


} // namespace

HEALTH_EXPLOSION* Healthexpl_FindFirstCrossing(int previous, int current, HEALTH_EXPLOSION* node) {
    for (; node; node = node->next) {
        if (node->threshold < previous && current <= node->threshold) return node;
    }
    return nullptr;
}

HEALTH_EXPLOSION* Healthexpl_FindNextCrossing(int previous, int current, HEALTH_EXPLOSION* node) {
    if (!node) return nullptr;
    node = node->next;
    return node && node->threshold < previous && current <= node->threshold ? node : nullptr;
}

int Healthexpl_Add(HEALTH_EXPLOSION** head, int threshold, int flags, EXPLOSION_TYPE* type) {
    auto* next = *head;
    auto* entry = static_cast<HEALTH_EXPLOSION*>(dk_malloc(sizeof(HEALTH_EXPLOSION)));
    if (!entry) {
        error_file() = original_data::str_005F2418;
        error_line() = 0x38;
        ::dk::_error(3, original_data::str_005F2440);
    }
    entry->threshold = threshold;
    entry->flags = flags;
    entry->type = type;
    while (next && next->threshold > entry->threshold) {
        head = &next->next;
        next = next->next;
    }
    entry->next = next;
    *head = entry;
    return 1;
}

void Healthexpl_FreeList(HEALTH_EXPLOSION** head) {
    for (auto* entry = *head; entry;) {
        auto* next = entry->next;
        void* allocation = entry;
        dk_free(&allocation);
        entry = next;
    }
    *head = nullptr;
}

} // namespace dk
