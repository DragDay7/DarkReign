#pragma once

#include <cstdint>

namespace dk {

// Pinned v1.4 00548ED0. Reads the collected MultiMenu slots (00713E1A,
// stride 0x10), local assignment (00713EAD), rules (00713F28), and map
// credits (0070F234, stride 0x3C), then publishes match state for the loader.
void Mm_InstantPrepareMatch();

// Stock solo Play's accepted branch at 0053438E–00534455. Call only after
// Play validation has set 00714120 and while the desktop (0070F44C) is live.
// Prepares the match, sets launch mode 2, and stops the desktop's event loop.
void Mm_InstantCommitMatch();

namespace mm_instant {

int LocalSlot();
int IsLocalHost();
int SlotType(int slot);
std::int8_t SlotStart(int slot);
std::uint8_t SlotClearance(int slot);
int SlotForStart(int start);
const char* SlotName(int slot);
int EmptySlot(int slot);
int HumanSlot(int slot);
void SetSlotReady(int slot, int ready);
void RequestLocalLaunch();

} // namespace mm_instant
} // namespace dk
