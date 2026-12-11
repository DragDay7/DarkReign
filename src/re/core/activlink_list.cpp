#include "core/activlink_list.h"
#include "core/dk_data.h"

#include "core/debug.h"

namespace dk {
namespace {

void assertion(int line, const char* expression) {
    ::dk::Debug_Assert(
        line, original_data::str_00611CA4,
        expression);
}

void* set_current(AL_LIST_ITERATOR* iterator, AL_LIST_NODE* node) {
    iterator->current = node;
    iterator->next = node ? node->next : nullptr;
    iterator->previous = node ? node->previous : nullptr;
    return node ? node->data : nullptr;
}

} // namespace

void LIST_create(AL_LIST* list) {
    if (!list) assertion(33, original_data::str_00611CD0);
    *list = {};
}

void LIST_destroy(AL_LIST* list) {
    if (!list) assertion(49, original_data::str_00611CD0);
    AL_LIST_ITERATOR iterator;
    LIST_iterate(&iterator, list);
    for (void* data = LIST_head(&iterator); data; data = LIST_next(&iterator)) {
        LIST_delete(&iterator);
    }
}

void LIST_append(AL_LIST* list, void* data) {
    if (!list) assertion(68, original_data::str_00611CD0);
    auto* node = static_cast<AL_LIST_NODE*>(
        ::dk::Debug_ReleaseMalloc(sizeof(AL_LIST_NODE)));
    *node = {data, list->tail, nullptr};
    if (list->tail) {
        list->tail->next = node;
    } else {
        list->head = node;
    }
    list->tail = node;
    ++list->count;
}

void LIST_iterate(AL_LIST_ITERATOR* iterator, AL_LIST* list) {
    if (!iterator) assertion(122, original_data::str_00611CD8);
    if (!list) assertion(123, original_data::str_00611CD0);
    iterator->current = nullptr;
    iterator->list = list;
}

void* LIST_head(AL_LIST_ITERATOR* iterator) {
    if (!iterator) assertion(135, original_data::str_00611CD8);
    if (!iterator->list) assertion(136, original_data::str_00611CDC);
    return set_current(iterator, iterator->list->head);
}

void* LIST_next(AL_LIST_ITERATOR* iterator) {
    if (!iterator) assertion(183, original_data::str_00611CD8);
    return set_current(iterator, iterator->next);
}

void LIST_unlink(AL_LIST_ITERATOR* iterator) {
    if (!iterator) assertion(229, original_data::str_00611CD8);
    if (!iterator->current) assertion(230, original_data::str_00611CE8);
    auto* node = iterator->current;
    if (node->previous) {
        node->previous->next = node->next;
    } else {
        iterator->list->head = node->next;
    }
    if (node->next) {
        node->next->previous = node->previous;
    } else {
        iterator->list->tail = node->previous;
    }
    --iterator->list->count;
    ::dk::Debug_ReleaseFree(
        reinterpret_cast<void**>(&iterator->current));
}

void LIST_delete(AL_LIST_ITERATOR* iterator) {
    if (!iterator) assertion(261, original_data::str_00611CD8);
    auto* node = iterator->current;
    if (!node) assertion(262, original_data::str_00611CE8);
    void* data = node->data;
    LIST_unlink(iterator);
    ::dk::Debug_ReleaseFree(&data);
}

} // namespace dk
