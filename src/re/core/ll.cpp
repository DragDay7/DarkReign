#include "core/ll.h"


#include <cstring>

namespace dk {
namespace {

LL_LINK* link_of(void* element) {
    return static_cast<LL_LINK*>(element) - 1;
}

void* raw_payload(const LL_LINK* link) {
    return const_cast<LL_LINK*>(link + 1);
}

void* payload(const LL_LINK* link) {
    return link ? raw_payload(link) : nullptr;
}

template<class Link>
void append(Link*& head, Link*& tail, Link* link) {
    if (!head) {
        head = link;
    }
    if (tail) {
        tail->next = link;
    }
    link->previous = tail;
    link->next = nullptr;
    tail = link;
}

template<class Link>
void unbind(Link*& head, Link*& tail, Link* link) {
    if (link->next) {
        link->next->previous = link->previous;
    }
    if (link->previous) {
        link->previous->next = link->next;
    }
    if (head == link) {
        head = link->next;
    }
    if (tail == link) {
        tail = link->previous;
    }
}

std::size_t stride_of(const LL_POOL* pool) {
    constexpr auto align = alignof(LL_LINK);
    return (pool->payload_size + sizeof(LL_LINK) + align - 1) & ~(align - 1);
}

std::size_t size_of_block(const LL_POOL* pool) {
    return stride_of(pool) * pool->elements_per_block + sizeof(LL_BLOCK);
}

LL_LINK* first_link(LL_BLOCK* block) {
    return reinterpret_cast<LL_LINK*>(block + 1);
}

LL_LINK* next_link(LL_LINK* link, std::size_t stride) {
    return reinterpret_cast<LL_LINK*>(static_cast<std::byte*>(raw_payload(link)) + stride - sizeof(LL_LINK));
}

LL_BLOCK* find_block(const LL_POOL* pool, const void* pointer) {
    const auto address = reinterpret_cast<std::uintptr_t>(pointer);
    const auto size = size_of_block(pool);
    for (auto* block = pool->head; block; block = block->next) {
        const auto base = reinterpret_cast<std::uintptr_t>(block);
        // Native accepts the block header and the inclusive upper endpoint.
        if (base <= address && address <= base + size) {
            return block;
        }
    }
    return nullptr;
}

void remove_block(LL_POOL* pool, LL_BLOCK* block) {
    if (!pool || !block) {
        return;
    }
    if (block->used == 0) {
        const auto stride = stride_of(pool);
        auto* link = first_link(block);
        for (std::uint32_t index = 0; index < pool->elements_per_block; ++index) {
            unbind(pool->free.head, pool->free.tail, link);
            link = next_link(link, stride);
        }
    }
    unbind(pool->head, pool->tail, block);
    void* allocation = block;
    dk_free(&allocation);
}

void close_pool(LL_POOL* pool) {
    if (pool) {
        while (pool->head) {
            remove_block(pool, pool->head);
        }
        *pool = {};
    }
}

void free_element(LL_LIST* list, void* element) {
    if (!list || !element) {
        return;
    }
    auto* pool = list->pool;
    auto* link = link_of(element);
    unbind(list->elements.head, list->elements.tail, link);
    append(pool->free.head, pool->free.tail, link);
    // Unlike allocation's ownership lookup, free looks up the payload address.
    auto* block = find_block(pool, element);
    if (block && --block->used == 0) {
        remove_block(pool, block);
    }
}

} // namespace

void* ll_alloc_elem(LL_LIST* list) {
    if (!list) {
        return nullptr;
    }
    auto* pool = list->pool;
    if (!pool->free.head) {
        ll_make_block(pool);
    }
    auto* link = pool->free.head;
    if (!link) {
        return nullptr;
    }
    if (auto* block = find_block(pool, link)) {
        ++block->used;
    }
    unbind(pool->free.head, pool->free.tail, link);
    append(list->elements.head, list->elements.tail, link);
    return raw_payload(link);
}

void ll_append_elem(void* element, LL_CHAIN* chain) {
    if (element && chain) {
        append(chain->head, chain->tail, link_of(element));
    }
}

void ll_close(LL_POOL* pool) {
    close_pool(pool);
}

void* ll_first_elem(const void* owner, LL_LINK* first) {
    return owner ? payload(first) : nullptr;
}

void ll_free_elem(LL_LIST* list, void* element) {
    free_element(list, element);
}

void* ll_get_bind(std::int32_t direction, void* element) {
    if (!element) {
        return nullptr;
    }
    const auto* link = link_of(element);
    return payload(direction == 1 ? link->next : link->previous);
}

LL_BLOCK* ll_inblock(const LL_POOL* pool, const void* address) {
    return find_block(pool, address);
}

void ll_insert_elem(void* element, std::int32_t direction, void* beside, LL_CHAIN* chain) {
    if (!element || !beside || !chain || element == beside) {
        return;
    }
    auto* link = link_of(element);
    auto* anchor = link_of(beside);
    if (direction == 4) {
        if (anchor->next) {
            anchor->next->previous = link;
        }
        link->next = anchor->next;
        anchor->next = link;
        link->previous = anchor;
        if (chain->tail == anchor) {
            chain->tail = link;
        }
    } else if (direction == 3) {
        if (anchor->previous) {
            anchor->previous->next = link;
        }
        link->previous = anchor->previous;
        anchor->previous = link;
        link->next = anchor;
        if (chain->head == anchor) {
            chain->head = link;
        }
    }
}

void* ll_last_elem(const void* owner, LL_LINK* last) {
    return owner ? payload(last) : nullptr;
}

void ll_make_block(LL_POOL* pool) {
    if (pool->elements_per_block == 0) return;
    const auto stride = stride_of(pool);
    const auto size = stride * pool->elements_per_block + sizeof(LL_BLOCK);
    auto* block = static_cast<LL_BLOCK*>(dk_malloc(size));
    if (!block) {
        return;
    }
    *block = {};
    append(pool->head, pool->tail, block);
    auto* link = first_link(block);
    for (std::uint32_t index = 0; index < pool->elements_per_block; ++index) {
        *link = {};
        std::memset(raw_payload(link), 0, pool->payload_size);
        append(pool->free.head, pool->free.tail, link);
        link = next_link(link, stride);
    }
}

LL_LIST* ll_make_list(LL_POOL* pool, LL_LIST* list) {
    if (list && pool) {
        list->pool = pool;
        list->elements = {};
    }
    return list;
}

void ll_move_elem(void* element, std::int32_t direction, void* beside, LL_CHAIN* chain) {
    if (element && beside && chain && element != beside) {
        unbind(chain->head, chain->tail, link_of(element));
        ll_insert_elem(element, direction, beside, chain);
    }
}

LL_POOL* ll_open(LL_POOL* pool, std::uint32_t payload_size, std::uint32_t elements_per_block) {
    if (pool) {
        if (pool->head) {
            close_pool(pool);
        }
        *pool = {};
        pool->payload_size = payload_size;
        pool->elements_per_block = elements_per_block;
    }
    return pool;
}

void ll_remove_block(LL_POOL* pool, LL_BLOCK* block) {
    remove_block(pool, block);
}

void ll_remove_list(LL_LIST* list) {
    if (list) {
        while (list->elements.head) {
            free_element(list, raw_payload(list->elements.head));
        }
    }
}

void ll_sort(LL_LIST* list, std::int16_t direction, LL_CompareCallback compare) {
    auto* current = list ? list->elements.head : nullptr;
    if (!current || !current->next) {
        return;
    }
    do {
        auto* selected = current;
        for (auto* candidate = current->next; candidate; candidate = candidate->next) {
            const auto result = compare(raw_payload(selected), raw_payload(candidate));
            if ((direction < 0 && result < 0) || (direction > 0 && result > 0)) {
                selected = candidate;
            }
        }
        if (selected != current) {
            ll_swap_elem(raw_payload(selected), raw_payload(current), &list->elements);
        }
        current = selected->next;
    } while (current);
}

void ll_swap_elem(void* first, void* second, LL_CHAIN* chain) {
    if (!first || !second || !chain || first == second) {
        return;
    }
    auto* a = link_of(first);
    auto* b = link_of(second);
    if (a->next == b) {
        unbind(chain->head, chain->tail, a);
        ll_insert_elem(first, 4, second, chain);
    } else if (a->previous == b) {
        unbind(chain->head, chain->tail, b);
        ll_insert_elem(second, 4, first, chain);
    } else {
        auto* previous = a->previous;
        unbind(chain->head, chain->tail, a);
        ll_insert_elem(first, 3, second, chain);
        unbind(chain->head, chain->tail, b);
        if (previous) {
            ll_insert_elem(second, 4, raw_payload(previous), chain);
        } else {
            ll_insert_elem(second, 3, raw_payload(chain->head), chain);
        }
    }
}

void ll_unbind_elem(void* element, LL_CHAIN* chain) {
    if (element) {
        unbind(chain->head, chain->tail, link_of(element));
    }
}

} // namespace dk
