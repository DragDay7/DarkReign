#include "core/genllist.h"
#include "core/dk_data.h"
#include "core/debug.h"


#include <bit>

namespace dk {
namespace {

struct AssertSite {
    std::int32_t line;
    const char* file;
    const char* expression;
};

void check(bool condition, AssertSite site) {
    if (condition) {
        return;
    }
    ::dk::Debug_Assert(
        site.line, site.file,
        site.expression);
}

constexpr std::int32_t add_word(std::int32_t value, std::uint32_t amount) {
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value) + amount);
}

constexpr std::int32_t subtract_word(std::int32_t left, std::int32_t right) {
    return std::bit_cast<std::int32_t>(
        static_cast<std::uint32_t>(left) - static_cast<std::uint32_t>(right));
}

bool invariant(const GLL* gll) {
    const auto position = gll->position;
    const auto count = gll->count;
    const auto after_tail = add_word(count, 1);
    return position >= 0 && position <= after_tail
        && (position != 0 || !gll->current)
        && (position != 1 || gll->current == gll->head)
        && (position != count || gll->current == gll->tail)
        && (position != after_tail || !gll->current)
        && (count == 0 || (gll->head && gll->tail))
        && (position < 1 || position > count || gll->current);
}

void check_invariant(const GLL* gll, AssertSite site) {
    check(invariant(gll), site);
}

void check_list(const GLL* gll, AssertSite nonnull, AssertSite valid) {
    check(gll != nullptr, nonnull);
    check_invariant(gll, valid);
}

bool off_right(const GLL* gll) {
    return gll->position > gll->count || gll->count == 0;
}

void check_current(const GLL* gll, AssertSite not_empty, AssertSite not_left, AssertSite not_right) {
    check(gll->count != 0, not_empty);
    check(gll->position != 0, not_left);
    check(!off_right(gll), not_right);
}

// The native free routine clears a stack-local copy, not the caller's pointer.
void free_local(void* ptr) {
    dk_free(&ptr);
}

} // namespace

GLL* GLL_Create() {
    auto* gll = static_cast<GLL*>(dk_malloc(sizeof(GLL)));
    if (gll) {
        *gll = {};
        check_invariant(gll, {57, original_data::str_005E4E4C, original_data::str_005E4E38});
    }
    return gll;
}

void GLL_Destroy(GLL* gll, GLL_DestroyCallback destroy) {
    if (!gll) {
        return;
    }
    check_invariant(gll, {73, original_data::str_005E4E88, original_data::str_005E4E74});
    auto* node = gll->head;
    while (node) {
        // Unlike Traverse and Find, Destroy reads the successor before the callback.
        auto* next = node->next;
        if (std::bit_cast<std::uintptr_t>(destroy) == UINTPTR_MAX) {
            dk_free(&node->data);
        } else if (destroy) {
            destroy(node->data);
        }
        free_local(node);
        node = next;
    }
    free_local(gll);
}

std::int32_t GLL_Insert(GLL* gll, void* data) {
    check_list(gll, {99, original_data::str_005E4EBC, original_data::str_005E4EB0}, {100, original_data::str_005E4EF8, original_data::str_005E4EE4});
    if (gll->position == 0 && gll->count != 0) {
        return GLL_Add(gll, data);
    }

    auto* node = static_cast<GLL_NODE*>(dk_malloc(sizeof(GLL_NODE)));
    if (!node) {
        return 1;
    }
    node->data = data;
    if (gll->count == 0) {
        node->next = nullptr;
        node->previous = nullptr;
        gll->tail = node;
        gll->current = node;
        gll->position = 1;
        gll->head = node;
    } else if (gll->position <= gll->count) {
        node->previous = gll->current->previous;
        node->next = gll->current;
        gll->current->previous = node;
        if (node->previous) {
            node->previous->next = node;
        } else {
            gll->head = node;
        }
        gll->current = node;
    } else {
        gll->tail->next = node;
        node->previous = gll->tail;
        node->next = nullptr;
        gll->tail = node;
        gll->current = node;
    }
    gll->count = add_word(gll->count, 1);
    check_invariant(gll, {129, original_data::str_005E4F34, original_data::str_005E4F20});
    return 0;
}

std::int32_t GLL_Add(GLL* gll, void* data) {
    check_list(gll, {145, original_data::str_005E4F68, original_data::str_005E4F5C}, {146, original_data::str_005E4FA4, original_data::str_005E4F90});
    check(!off_right(gll) || gll->count == 0, {147, original_data::str_005E4FFC, original_data::str_005E4FCC});
    if (off_right(gll) && gll->count != 0) {
        return GLL_Insert(gll, data);
    }

    auto* node = static_cast<GLL_NODE*>(dk_malloc(sizeof(GLL_NODE)));
    if (!node) {
        return 1;
    }
    node->data = data;
    if (gll->count == 0) {
        node->next = nullptr;
        node->previous = nullptr;
        gll->tail = node;
        gll->current = node;
        gll->position = 0;
        gll->head = node;
    } else if (gll->position == 0) {
        gll->head->previous = node;
        node->previous = nullptr;
        node->next = gll->head;
        gll->current = node;
        gll->head = node;
    } else {
        node->previous = gll->current;
        node->next = gll->current->next;
        gll->current->next = node;
        if (node->next) {
            node->next->previous = node;
        } else {
            gll->tail = node;
        }
        gll->current = node;
    }
    gll->position = add_word(gll->position, 1);
    gll->count = add_word(gll->count, 1);
    check_invariant(gll, {177, original_data::str_005E5038, original_data::str_005E5024});
    return 0;
}

std::int32_t GLL_OrderedInsert(GLL* gll, void* data, GLL_CompareCallback compare) {
    GLL_First(gll);
    while (!off_right(gll) && compare(data, GLL_Get(gll)) > 0) {
        GLL_Next(gll);
    }
    return GLL_Insert(gll, data);
}

void* GLL_Remove(GLL* gll) {
    check_list(gll, {210, original_data::str_005E506C, original_data::str_005E5060}, {211, original_data::str_005E50A8, original_data::str_005E5094});
    check_current(gll, {212, original_data::str_005E50E0, original_data::str_005E50D0}, {213, original_data::str_005E511C, original_data::str_005E5108},
                  {214, original_data::str_005E5158, original_data::str_005E5144});
    auto* node = gll->current;
    void* data = node->data;
    if (node->previous) {
        node->previous->next = node->next;
    } else {
        gll->head = node->next;
    }
    if (node->next) {
        node->next->previous = node->previous;
    } else {
        gll->tail = node->previous;
    }
    gll->current = node->next;
    gll->count = subtract_word(gll->count, 1);
    free_local(node);
    check_invariant(gll, {226, original_data::str_005E5194, original_data::str_005E5180});
    return data;
}

void* GLL_CircRemove(GLL* gll) {
    auto* data = GLL_Remove(gll);
    if (off_right(gll)) {
        GLL_First(gll);
    }
    return data;
}

void* GLL_Replace(GLL* gll, void* data) {
    check_list(gll, {255, original_data::str_005E51C8, original_data::str_005E51BC}, {256, original_data::str_005E5204, original_data::str_005E51F0});
    check_current(gll, {257, original_data::str_005E523C, original_data::str_005E522C}, {258, original_data::str_005E5278, original_data::str_005E5264},
                  {259, original_data::str_005E52B4, original_data::str_005E52A0});
    auto* old = gll->current->data;
    gll->current->data = data;
    check_invariant(gll, {264, original_data::str_005E52F0, original_data::str_005E52DC});
    return old;
}

void* GLL_Get(GLL* gll) {
    check_list(gll, {274, original_data::str_005E5324, original_data::str_005E5318}, {275, original_data::str_005E5360, original_data::str_005E534C});
    check_current(gll, {276, original_data::str_005E5398, original_data::str_005E5388}, {277, original_data::str_005E53D4, original_data::str_005E53C0},
                  {278, original_data::str_005E5410, original_data::str_005E53FC});
    return gll->current->data;
}

void GLL_First(GLL* gll) {
    check_list(gll, {290, original_data::str_005E5444, original_data::str_005E5438}, {291, original_data::str_005E5480, original_data::str_005E546C});
    if (gll->head) {
        gll->position = 1;
        gll->current = gll->head;
    }
    check_invariant(gll, {297, original_data::str_005E54BC, original_data::str_005E54A8});
}

void GLL_Last(GLL* gll) {
    check_list(gll, {307, original_data::str_005E54F0, original_data::str_005E54E4}, {308, original_data::str_005E552C, original_data::str_005E5518});
    if (gll->tail) {
        gll->current = gll->tail;
        gll->position = gll->count;
    }
    check_invariant(gll, {314, original_data::str_005E5568, original_data::str_005E5554});
}

void GLL_Next(GLL* gll) {
    check_list(gll, {325, original_data::str_005E559C, original_data::str_005E5590}, {326, original_data::str_005E55D8, original_data::str_005E55C4});
    if (!off_right(gll)) {
        gll->current = gll->current ? gll->current->next : gll->head;
        gll->position = add_word(gll->position, 1);
    }
    check_invariant(gll, {333, original_data::str_005E5614, original_data::str_005E5600});
}

void GLL_Prev(GLL* gll) {
    check_list(gll, {343, original_data::str_005E5648, original_data::str_005E563C}, {344, original_data::str_005E5684, original_data::str_005E5670});
    if (gll->position != 0) {
        gll->current = gll->current ? gll->current->previous : gll->tail;
        gll->position = subtract_word(gll->position, 1);
    }
    check_invariant(gll, {351, original_data::str_005E56C0, original_data::str_005E56AC});
}

void GLL_Goto(GLL* gll, std::int32_t target) {
    check_list(gll, {363, original_data::str_005E56F4, original_data::str_005E56E8}, {364, original_data::str_005E5730, original_data::str_005E571C});
    auto position = gll->position;
    auto distance = subtract_word(target, position);
    if (target > position) {
        if (off_right(gll)) {
            return;
        }
        auto* node = gll->current;
        if (!node) {
            node = gll->head;
            position = add_word(position, 1);
            distance = subtract_word(distance, 1);
        }
        for (std::int32_t walked = 0; walked < distance && node; ++walked) {
            node = node->next;
            position = add_word(position, 1);
        }
        gll->current = node;
        gll->position = position;
    } else if (distance < 0) {
        if (position == 0) {
            return;
        }
        auto* node = gll->current;
        if (!node) {
            node = gll->tail;
            position = subtract_word(position, 1);
            distance = add_word(distance, 1);
        }
        for (std::int32_t walked = 0; walked > distance && node; --walked) {
            node = node->previous;
            position = subtract_word(position, 1);
        }
        gll->current = node;
        gll->position = position;
    }
    check_invariant(gll, {405, original_data::str_005E576C, original_data::str_005E5758});
}

std::int32_t GLL_Traverse(GLL* gll, GLL_VisitCallback visit) {
    check_list(gll, {425, original_data::str_005E57A0, original_data::str_005E5794}, {426, original_data::str_005E57DC, original_data::str_005E57C8});
    std::uint32_t sum = 0;
    std::int32_t position = 1;
    for (auto* node = gll->head; node; node = node->next) {
        sum += static_cast<std::uint32_t>(visit(node->data, position));
        position = add_word(position, 1);
    }
    check_invariant(gll, {431, original_data::str_005E5818, original_data::str_005E5804});
    return std::bit_cast<std::int32_t>(sum);
}

std::int32_t GLL_Find(GLL* gll, GLL_CompareCallback compare, void* key) {
    check_list(gll, {446, original_data::str_005E584C, original_data::str_005E5840}, {447, original_data::str_005E5888, original_data::str_005E5874});
    std::int32_t result = -1;
    std::int32_t position = 0;
    for (auto* node = gll->head; node && result < 0; node = node->next) {
        result = compare(node->data, key);
        position = add_word(position, 1);
    }
    check_invariant(gll, {452, original_data::str_005E58C4, original_data::str_005E58B0});
    return result == 0 ? position : 0;
}

} // namespace dk
