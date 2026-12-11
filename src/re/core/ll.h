#pragma once

#include "platform/dk_platform.h"

namespace dk {


struct LL_LINK {
    LL_LINK* previous;
    LL_LINK* next;
};

struct LL_CHAIN {
    LL_LINK* head;
    LL_LINK* tail;
};

struct LL_BLOCK {
    LL_BLOCK* previous;
    LL_BLOCK* next;
    std::uint32_t used;
};

struct LL_POOL {
    LL_BLOCK* head;
    LL_BLOCK* tail;
    LL_CHAIN free;
    std::uint32_t payload_size;
    std::uint32_t elements_per_block;
};

struct LL_LIST {
    LL_POOL* pool;
    LL_CHAIN elements;
};



using LL_CompareCallback = std::int16_t (*)(void* left, void* right);

void* ll_alloc_elem(LL_LIST* list);
void ll_append_elem(void* element, LL_CHAIN* chain);
void ll_close(LL_POOL* pool);
void* ll_first_elem(const void* owner, LL_LINK* first);
void ll_free_elem(LL_LIST* list, void* element);
void* ll_get_bind(std::int32_t direction, void* element);
LL_BLOCK* ll_inblock(const LL_POOL* pool, const void* address);
void ll_insert_elem(void* element, std::int32_t direction, void* beside, LL_CHAIN* chain);
void* ll_last_elem(const void* owner, LL_LINK* last);
void ll_make_block(LL_POOL* pool);
LL_LIST* ll_make_list(LL_POOL* pool, LL_LIST* list);
void ll_move_elem(void* element, std::int32_t direction, void* beside, LL_CHAIN* chain);
LL_POOL* ll_open(LL_POOL* pool, std::uint32_t payload_size, std::uint32_t elements_per_block);
void ll_remove_block(LL_POOL* pool, LL_BLOCK* block);
void ll_remove_list(LL_LIST* list);
void ll_sort(LL_LIST* list, std::int16_t direction, LL_CompareCallback compare);
void ll_swap_elem(void* first, void* second, LL_CHAIN* chain);
void ll_unbind_elem(void* element, LL_CHAIN* chain);

} // namespace dk
