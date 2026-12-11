#pragma once

namespace dk::mm_instant_ui { struct Object; struct Mouse; }

namespace dk::mm_instant_rules {

// Stock solo host paths. Remote recipients and client transport are not supported.
void AnnounceRules();
void PublishLocalSlot();

void SetSlotSide(int slot, int side);
void SetSlotStart(int slot, int start);
void SetSlotTeam(int slot, int team);
void SetSlotColour(int slot, int colour);
void SetSlotHandicap(int slot, int handicap);
void SetSlotType(int slot, int type);
void SetSlotRelation(int slot, int other, int relation);
int UpdateChatSlotType(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
void SetLocalSide(int side);
void SetLocalStart(int start);
void SetLocalTeam(int team);
void SetLocalColour(int colour);
void SetLocalHandicap(int handicap);
void SetLocalRelation(int other, int relation);

// Not bound here: max-player access (00593090 / 005928D0) requires session
// descriptor APIs, and the Tech Level description refresh (0054BD10) is UI.

} // namespace dk::mm_instant_rules
