#pragma once

#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_ui.h"

namespace dk::mm_instant {

enum class ChatPlayFailure {
    ExpansionArt,
    OneTeam,
    UnassignedStart,
};

// Terminal solo Play rejections: show the stock message, then clear 00714104.
void RejectChatPlay(ChatPlayFailure failure);
void RejectChatPlayTooManyPlayers(int map_slots, int occupied_slots);

// The stock Play handler reports each missing group before clearing 00714104.
void ReportChatPlayMissingTeam(int slot);
void ClearChatLaunchAttempt();
// Solo roster checks at 0053DD07–0053EA3B, after stock media/art detection.
// False means the native rejection branch has already displayed its message.
bool ValidateChatPlayRoster();
void RequestLocalChatMedia(); // 0058EBA0
int WaitForLocalChatMedia(); // 0058EC30
// Random-placement branch of the stock Play callback after validation (0053EA75).
void AssignRandomChatStarts();
int PlayInstantAction(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
void CheckChatPlayMedia();
void InitializeChatWaitEvents();
void DestroyChatWaitEvents();
void AppendChatNotice(const char* text, unsigned remap_offset);
// 005227F0: localized Yes/No modal with a temporary desktop poll callback.
int MenuPopupLocalizedYesNo(Mm*, MenuPoll, const char* title, const char* fallback, ...);

// Source dependencies, not trampolines to the pinned image.
// Solo slot/control reconciliation following the empty incoming queue at 0053713C.
void RefreshLocalChatSlots();
// 00520460: use the stock localized message popup with context at 0070F448.
void ShowChatPlayMessage(const char* key, const char* fallback, ...);
// 005214B0: show the supplied title and description in the stock message box.
void ShowChatPlayMessageText(const char* title, const char* description);
// 005A8EE0: format a localized template into a stock IString.
void FormatChatPlayString(const char* key, String* result, const char* fallback, ...);

} // namespace dk::mm_instant
