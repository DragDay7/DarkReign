#pragma once

#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_ui.h"

namespace dk::mm_instant {

struct Bitmap;
struct NativeRect;
struct ScrollItem;
struct TIButton;

void PopulateNetworkChatStartup(ChatStartupStrings& strings);
int CancelInstantAction(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int PlayInstantAction(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);

void ChatStart();                                // 00532CF0
void ChatPopupPoll(Mouse*);                       // 00534200
void ChatPoll(Mouse*);                            // 00534260
void ChatLifecyclePoll(Mouse*);
void ChatStop();                                 // 00534210
void ChatPrevious();                             // 0054A0A0
void SendChatRules(int slot);                    // 0054A090
int SendChatRule(const char* rule, int);          // 0054A040
int ChatBack(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChatKickSelected(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChatEditSubmit(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChatSessionNameChanged(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
void QueueChatMessage(std::uint32_t flags, const char* name, const char* message);
void DrainChatMessages();
void RefreshNetworkChatSettings();
void ChatMapDescription(String*);                // 005464C0
int ChatTeamAvailable(int team);                 // 00546510
int ChatSlotTaken(int slot);                     // 00546590
int ChatSlotCreator(int slot);                   // 005465A0
int ChatSlotComputer(int slot);                  // 005465D0
void ChatResetTeamRows(int slot);                // 00546600
void ChatPlacementInterface(int manual);
int ChatPlacementChanged(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChatTogranChanged(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChatAlliancesChanged(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChangeChatMapPickerMode(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int SelectInstantMap(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int HighlightInstantMapRow(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
void CollectInstantMapRows();
int UpdateChatSlotSide(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int UpdateChatSlotAlliance(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int UpdateChatSlotTeam(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int UpdateChatSlotHandicap(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int ChatBriefingCharacterWidth(int character);
void ChatAddBriefingLine(const char* line);
void ChatUpdateTechDescription();
void SendChatText(String*);
String* ChatFileTransferStatusText(String* result, unsigned status);
NativeRect* ChatAssignRect(NativeRect*, void*, NativeRect* result, const NativeRect*);
String* ChatConstructEmptyString(String*, void*);
Bitmap* ChatConstructEmptyBitmap(Bitmap*, void*);
void* DeleteChatListNode(void*, void*, unsigned);
void* DeleteChatMessageNode(void*, void*, unsigned);
ScrollItem* ChatScrollListAt(void*, void*, unsigned);
void AppendChatListNode(void*, void*, void*);
void UnlinkChatListNode(void*, void*, void*);
void DestroyChatList(void*, void*);
TIButton* ConstructChatAlliance(TIButton*, void*, const char*, mm_instant_ui::EventHandler,
    const NativeRect*, const Bitmap*, const Bitmap*, const Bitmap*, const Bitmap*);
void DrawChatAlliance(TIButton*, void*, const NativeRect*);
TIButton* DeleteChatAlliance(TIButton*, void*, unsigned);
void DestroyChatIOButton(TIButton*, void*);
void ChatLoadBriefing();
void ChatResetBriefingRules();
int ChatRandomMapRedraw(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int SelectChatRandomMap(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
Layer* CreateChatTransferPopup();
void ChatTransferHostPoll(Mouse*);
void ChatTransferClientPoll(Mouse*);
int RunChatTransferHost();
void RunChatTransferClient();
void RefreshChatTransferPopup();
Layer* OpenChatMinimapTransfer(bool sending);
bool ChatHasTileset(std::uint32_t);
void RefreshGuestChatControls();
int ConfirmChatOverwrite();

} // namespace dk::mm_instant

#define DK_MM_CHAT_BINDINGS(X) \
    X(0x00526840U, mm_instant::ConstructChatAlliance, "MultiMenu:mm_chat.obj") \
    X(0x005268F0U, mm_instant::DrawChatAlliance, "MultiMenu:mm_chat.obj") \
    X(0x00532CF0U, mm_instant::ChatStart, "MultiMenu:mm_chat.obj") \
    X(0x00534200U, mm_instant::ChatPopupPoll, "MultiMenu:mm_chat.obj") \
    X(0x00534210U, mm_instant::ChatStop, "MultiMenu:mm_chat.obj") \
    X(0x00534260U, mm_instant::ChatLifecyclePoll, "MultiMenu:mm_chat.obj") \
    X(0x0053D160U, mm_instant::ChatBack, "MultiMenu:mm_chat.obj") \
    X(0x0053D1C0U, mm_instant::CancelInstantAction, "MultiMenu:mm_chat.obj") \
    X(0x0053D260U, mm_instant::ChatKickSelected, "MultiMenu:mm_chat.obj") \
    X(0x0053D440U, mm_instant::ChatEditSubmit, "MultiMenu:mm_chat.obj") \
    X(0x0053D470U, mm_instant::PlayInstantAction, "MultiMenu:mm_chat.obj") \
    X(0x00540130U, mm_instant::SelectInstantMap, "MultiMenu:mm_chat.obj") \
    X(0x00541F00U, mm_instant::HighlightInstantMapRow, "MultiMenu:mm_chat.obj") \
    X(0x00542110U, mm_instant::ChangeChatMapPickerMode, "MultiMenu:mm_chat.obj") \
    X(0x00542150U, mm_instant::CollectInstantMapRows, "MultiMenu:mm_chat.obj") \
    X(0x00542480U, mm_instant::ChatRandomMapRedraw, "MultiMenu:mm_chat.obj") \
    X(0x005424A0U, mm_instant::SelectChatRandomMap, "MultiMenu:mm_chat.obj") \
    X(0x005464C0U, mm_instant::ChatMapDescription, "MultiMenu:mm_chat.obj") \
    X(0x00546510U, mm_instant::ChatTeamAvailable, "MultiMenu:mm_chat.obj") \
    X(0x00546590U, mm_instant::ChatSlotTaken, "MultiMenu:mm_chat.obj") \
    X(0x005465A0U, mm_instant::ChatSlotCreator, "MultiMenu:mm_chat.obj") \
    X(0x005465D0U, mm_instant::ChatSlotComputer, "MultiMenu:mm_chat.obj") \
    X(0x00546600U, mm_instant::ChatResetTeamRows, "MultiMenu:mm_chat.obj") \
    X(0x005471D0U, mm_instant::ChatPlacementInterface, "MultiMenu:mm_chat.obj") \
    X(0x005475B0U, mm_instant::ChatSessionNameChanged, "MultiMenu:mm_chat.obj") \
    X(0x00547640U, mm_instant::ChatTogranChanged, "MultiMenu:mm_chat.obj") \
    X(0x00547D00U, mm_instant::ChatAlliancesChanged, "MultiMenu:mm_chat.obj") \
    X(0x005480C0U, mm_instant::ChatPlacementChanged, "MultiMenu:mm_chat.obj") \
    X(0x00548730U, mm_instant::UpdateChatSlotSide, "MultiMenu:mm_chat.obj") \
    X(0x00548D70U, mm_instant::UpdateChatSlotAlliance, "MultiMenu:mm_chat.obj") \
    X(0x00548DC0U, mm_instant::UpdateChatSlotTeam, "MultiMenu:mm_chat.obj") \
    X(0x00548E80U, mm_instant::UpdateChatSlotHandicap, "MultiMenu:mm_chat.obj") \
    X(0x00549560U, mm_instant::ChatMessage, "MultiMenu:mm_chat.obj") \
    X(0x005496C0U, mm_instant::ChatKicked, "MultiMenu:mm_chat.obj") \
    X(0x00549730U, mm_instant::ChatDisconnected, "MultiMenu:mm_chat.obj") \
    X(0x005497A0U, mm_instant::ChatHostChanged, "MultiMenu:mm_chat.obj") \
    X(0x00549870U, mm_instant::ChatBriefingCharacterWidth, "MultiMenu:mm_chat.obj") \
    X(0x005498B0U, mm_instant::ChatAddBriefingLine, "MultiMenu:mm_chat.obj") \
    X(0x005499B0U, mm_instant::ChatLoadBriefing, "MultiMenu:mm_chat.obj") \
    X(0x00549CE0U, mm_instant::ChatResetBriefingRules, "MultiMenu:mm_chat.obj") \
    X(0x0054A040U, mm_instant::SendChatRule, "MultiMenu:mm_chat.obj") \
    X(0x0054A090U, mm_instant::SendChatRules, "MultiMenu:mm_chat.obj") \
    X(0x0054A0A0U, mm_instant::ChatPrevious, "MultiMenu:mm_chat.obj") \
    X(0x0054A300U, mm_instant::SendChatText, "MultiMenu:mm_chat.obj") \
    X(0x0054BD10U, mm_instant::ChatUpdateTechDescription, "MultiMenu:mm_chat.obj") \
    X(0x0054C0F0U, mm_instant::ChatFileTransferStatusText, "MultiMenu:mm_chat.obj") \
    X(0x0054C1E0U, mm_instant::CreateChatTransferPopup, "MultiMenu:mm_chat.obj") \
    X(0x0054CF60U, mm_instant::ChatTransferHostPoll, "MultiMenu:mm_chat.obj") \
    X(0x0054D510U, mm_instant::RunChatTransferHost, "MultiMenu:mm_chat.obj") \
    X(0x0054D610U, mm_instant::ChatTransferClientPoll, "MultiMenu:mm_chat.obj") \
    X(0x0054DB10U, mm_instant::RunChatTransferClient, "MultiMenu:mm_chat.obj") \
    X(0x0054DDB0U, mm_instant::DeleteChatAlliance, "MultiMenu:mm_chat.obj") \
    X(0x0054DFF0U, mm_instant::ChatAssignRect, "MultiMenu:mm_chat.obj") \
    X(0x0054E040U, mm_instant::ChatConstructEmptyString, "MultiMenu:mm_chat.obj") \
    X(0x0054E060U, mm_instant::ChatConstructEmptyBitmap, "MultiMenu:mm_chat.obj") \
    X(0x0054E1E0U, mm_instant::DestroyChatIOButton, "MultiMenu:mm_chat.obj") \
    X(0x0054E520U, mm_instant::DeleteChatListNode, "MultiMenu:mm_chat.obj") \
    X(0x0054E590U, mm_instant::DestroyChatList, "MultiMenu:mm_chat.obj") \
    X(0x0054E5F0U, mm_instant::DeleteChatListNode, "MultiMenu:mm_chat.obj") \
    X(0x0054E660U, mm_instant::DeleteChatMessageNode, "MultiMenu:mm_chat.obj") \
    X(0x0054E6E0U, mm_instant::ChatScrollListAt, "MultiMenu:mm_chat.obj") \
    X(0x0054E700U, mm_instant::AppendChatListNode, "MultiMenu:mm_chat.obj") \
    X(0x0054E740U, mm_instant::UnlinkChatListNode, "MultiMenu:mm_chat.obj") \
    X(0x0054E790U, mm_instant::UnlinkChatListNode, "MultiMenu:mm_chat.obj")
