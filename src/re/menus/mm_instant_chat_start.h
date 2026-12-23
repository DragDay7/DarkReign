#pragma once

namespace dk::mm_instant {

// Apply received rules after a guest has joined and before refreshing the slot rows.
bool RefreshGuestChatTogranAndHandicap(bool initial);
void SelectChatManagedSlot(int slot);

} // namespace dk::mm_instant
