#pragma once

#include "core/dk_structs.h"

namespace dk {

void LIST_create(AL_LIST* list);
void LIST_destroy(AL_LIST* list);
void LIST_append(AL_LIST* list, void* data);
void LIST_iterate(AL_LIST_ITERATOR* iterator, AL_LIST* list);
void* LIST_head(AL_LIST_ITERATOR* iterator);
void* LIST_next(AL_LIST_ITERATOR* iterator);
void LIST_unlink(AL_LIST_ITERATOR* iterator);
void LIST_delete(AL_LIST_ITERATOR* iterator);

} // namespace dk
