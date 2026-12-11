#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_ui.h"

#include <cstdint>

namespace dk {

// Mm_Main (00524F10); the shell supplies the menu mode and startup settings.
void Mm_InstantAction_Main();
#ifdef DARKREIGN_PORTMASTER
inline constexpr int handheld_options_video_state = 8;
void Mm_HandheldOptions_Main();
#endif

namespace mm_instant {

struct Desktop;
struct Layer;
struct StaticLabel;
struct Edit;
struct String;
struct ScrollItem;
struct ChatSlot;
inline std::uint8_t* preview_pixels{};
inline Desktop* active_native_desktop{};
inline ChatSlot* lobby_chat_controls[8]{};
inline Layer* lobby_transcript{};
inline String* lobby_credit_text{};
inline String* lobby_chat_input{};
inline String* lobby_session_name{};
inline String* internet_contact_name{};
inline String* internet_contact_address{};
inline String* internet_message_text{};
inline Layer* lobby_map_list{};
inline StaticLabel* lobby_map_dimensions{};
inline StaticLabel* lobby_map_players{};
inline Layer* lobby_map_popup{};
inline Layer* lobby_main_page{};
struct TransportPages {
    Layer *internet_contact_page, *internet_contacts;
    Edit *internet_contact_name, *internet_contact_address;
    Layer *online_page, *online_rooms, *online_games, *online_players, *online_messages;
    StaticLabel* online_room_label;
    Edit* online_message_entry;
    Layer *server_page, *server_list;
    StaticLabel* server_label;
};
inline TransportPages transport_pages{};
inline char desktop_edit_buffer[256]{};
inline Layer* lan_setup_page{};
inline Layer* lobby_transfer_popup{};
inline ScrollItem* internet_editing_contact{};
inline int internet_private_message{};
struct Mouse;
struct NativePoint;
struct InterfaceFont;
struct MapResourceMarker {
    std::int32_t x, y;
};

struct Mm {
    const char* asset_root;
    Desktop* desktop;
    InterfaceFont* fonts[12];
    Layer* backdrop;
    TILE_BITMAP map_bitmap;
    MapResourceMarker* map_markers[5];
};
inline Mm active_menu{};
using MenuPoll = void (*)(Mouse*);

void InitializeMenuDesktopPointer();
Mm* ConstructMenu(Mm*);
void InitializeMenuSystem(Mm*);
void ShutdownMenu(Mm*);
void InitializeMenuDesktop(Mm*);
void RunMenu(Mm*);
Layer* ConstructMenuTextPopup(Layer*, void*, const char* name, mm_instant_ui::EventHandler,
                                         const NativePoint*, InterfaceFont*, const char* heading);
Layer* OpenMenuPopup(Mm*, void*, const char* name, const char* heading, const char* caption, int show);
void CloseMenuPopup(Mm*, void*, Layer* popup, int destroy);
void MenuPopupError(Mm*, const char* title, const char* fallback, ...);
void MenuPopupErrorWithPoll(Mm*, MenuPoll, const char* title, const char* fallback, ...);
int MenuPopupConfirm(Mm*, const char* title, const char* fallback, ...);
int MenuPopupYesNo(Mm*, MenuPoll, const char* title, const char* caption, ...);
int MenuPopupHaveCd(Mm*, const char* title, const char* fallback, ...);
int EnforceMenuCd(Mm*);
void BrowseMenuSave(void* header, const char* path);
void LoadMenuSave(const char* path);
void SaveMenuPreview(const char* path, const void* bitmap);
void SetMenuPoll(MenuPoll poll);
Mm* ActiveMenu();
void ExitMenuFrom(Layer* page);
void ShowMenuChatFrom(Layer* page);

struct String {
    char* data;
    std::uint32_t capacity;
    std::uint32_t length;
};

struct LayerRect {
    int x, y, width, height;
};

// IString temporaries still live when the startup controls return.
struct ChatStartupStrings {
    String description; // ebp-0x70
    String text;        // ebp-0x58
};

// These callbacks are source-side MultiMenu dependencies, not gateways to the
// original image. Their VAs describe the pinned operations they must reproduce.
// ConstructDesktop must publish its asset directory at 00612BB4 for font init.
Desktop* ConstructDesktop(void* storage, const char* name, const char* background,
                          const char* asset_directory); // 005ABA90 and the temporary bitmap setup
Layer* ConstructBackdrop(void* storage, const char* name); // 005A0940, null event callback
// 005AD4D0 with null event callback; destroy the temporary TIBitmap and
// IString after the TILayer has taken its own copy.
Layer* ConstructBitmapLayer(void* storage, const char* name, const char* background,
                            LayerRect bitmap, LayerRect layer);

void PopulateMainPageControls(Layer* page); // 0056D0BB onward
// The pinned common constructor calls these before constructing the chat
// page. Preserve their initialization effects/owned objects, not their
// unrelated entry routes or network event processing.
void CompleteInternetPageInit(Layer* backdrop); // 0054EB49 onward, after two IStrings
void CompleteActivNetPageInit(Layer* backdrop); // 00556389 onward, after one IString
void InitActivNetServerPage(Layer* backdrop);   // 00575BF0
void InitLanPage(Layer* backdrop);              // 00572C40
void PopulateChatPageControls(Layer* page);     // 0052851E onward, Instant Action
void InitializeChatTerrains();                 // 0053163A onward

void ChatPoll(Mouse* mouse); // 00534260; dispatches accepted Play
void ChatMessage(unsigned long from, const char* name, const char* message); // 00549560
void ChatKicked();           // 005496C0
void ChatDisconnected();     // 00549730
void ChatHostChanged();      // 005497A0

// 00532E25–00533D32, admitted path: populate the controls and load "default"
// through the stock scenario/preview path. Return the two live IStrings for
// cleanup after the local rules and slot defaults are published.
void PopulateChatStartupControls(ChatStartupStrings& strings);
void ApplyInitialChatSlotTypes(); // 00534140–00534187, including the temporary IObj

// TIDesktop virtual operations. Run dispatches the stock page callbacks,
// including Cancel and match start; the entry does not launch a match itself.
void DesktopLoad(Desktop* desktop);                      // slot 0x28
void DesktopRun(Desktop* desktop);                       // slot 0x38
void DesktopSave(Desktop* desktop);                      // slot 0x2C
void DesktopShutdown(Desktop* desktop);                  // slot 0x24
void DesktopDelete(Desktop* desktop);                    // slot 0, deleting flag 1
void DesktopSetVisible(Desktop* desktop, Layer* layer);   // slot 0x6C
void DesktopSetInvisible(Desktop* desktop, Layer* layer); // slot 0x70
String* ConstructString(String* string, void*, const char* text); // 005A0280
String* CopyString(String*, void*, const String*); // 005A0220
String* FillString(String*, void*, std::uint32_t count, char); // 005A0300
String* AssignString(String* string, void*, String* result, const char* text); // 005A04F0
String* AssignStringObject(String* string, void*, String* result, const String* source); // 005A0380
void DestroyString(String* string);                       // 005A0820, destructor only
void DestroyStringEntry(String*, void*);
void FormatString(String*, std::uint32_t buffer_length, const char* format, ...);
int CompareStringText(const String*, void*, const char*);
int CompareStrings(const String*, void*, const String*);
int StringHasSpaces(const String*, void*);
void ReplaceStringSpaces(String*, void*);

// Common allocation domain for native-layout objects owned by the entry.
void* AllocateObject(std::size_t size); // 004DCC90
void DeleteObject(void* object);          // 004DCCE0

} // namespace mm_instant
} // namespace dk

#define DK_MM_ENTRY_BINDINGS(X) \
    X(0x0051F6B0U, mm_instant::InitializeMenuDesktopPointer, "MultiMenu:mm.obj") \
    X(0x0051F6C0U, mm_instant::ConstructMenu, "MultiMenu:mm.obj") \
    X(0x0051F6D0U, mm_instant::InitializeMenuSystem, "MultiMenu:mm.obj") \
    X(0x0051F700U, mm_instant::ShutdownMenu, "MultiMenu:mm.obj") \
    X(0x0051F920U, mm_instant::InitializeMenuDesktop, "MultiMenu:mm.obj") \
    X(0x005201E0U, mm_instant::RunMenu, "MultiMenu:mm.obj") \
    X(0x00520260U, mm_instant::OpenMenuPopup, "MultiMenu:mm.obj") \
    X(0x00520440U, mm_instant::CloseMenuPopup, "MultiMenu:mm.obj") \
    X(0x00520460U, mm_instant::MenuPopupError, "MultiMenu:mm.obj") \
    X(0x00520C70U, mm_instant::MenuPopupErrorWithPoll, "MultiMenu:mm.obj") \
    X(0x00521AD0U, mm_instant::MenuPopupConfirm, "MultiMenu:mm.obj") \
    X(0x005235E0U, mm_instant::MenuPopupYesNo, "MultiMenu:mm.obj") \
    X(0x005241C0U, mm_instant::MenuPopupHaveCd, "MultiMenu:mm.obj") \
    X(0x00524EE0U, mm_instant::EnforceMenuCd, "MultiMenu:mm.obj") \
    X(0x00524F10U, Mm_InstantAction_Main, "MultiMenu:mm.obj") \
    X(0x00524FF0U, mm_instant::BrowseMenuSave, "MultiMenu:mm.obj") \
    X(0x00525050U, mm_instant::LoadMenuSave, "MultiMenu:mm.obj") \
    X(0x005251E0U, mm_instant::SaveMenuPreview, "MultiMenu:mm.obj")

#define DK_MM_TEXT_POPUP_BINDINGS(X) \
    X(0x005AD7F0U, mm_instant::ConstructMenuTextPopup, "IfTactics:TiLayer.obj")
