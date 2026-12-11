#pragma once

#include "core/dk_structs.h"

namespace dk {

void Event_PushEvent(INPUT_EVENT** tail, INPUT_EVENT** head);
void Event_ClearEventQueue(INPUT_EVENT* head);
void Event_ResetEvents();
void Event_ClearEvents(INPUT_EVENT** head, INPUT_EVENT** tail);
int Event_PeekEvent(const INPUT_EVENT* head, INPUT_EVENT* event);
int Event_GetEvent(INPUT_EVENT** tail, INPUT_EVENT** head, INPUT_EVENT* event);

} // namespace dk
