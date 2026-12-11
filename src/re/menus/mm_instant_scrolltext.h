#pragma once

#include "menus/mm_instant_scrollbox.h"

namespace dk::mm_instant {

struct ScrollText;
struct ScrollDropText;
struct ScrollItem;
struct ScrollBitmapObject;
struct InterfaceRemap {
    const std::uint8_t* table;
    std::uint32_t offset;
};
struct ScrollText {
    const std::uintptr_t* vtable;
    ScrollText* next;
    ScrollText* previous;
    NativeRect rect;
    std::uint32_t item_flags;
    Layer* owner;
    String text;
    InterfaceFont* font;
    InterfaceRemap remap;
    std::uint32_t style;
};
struct ScrollDropText {
    ScrollText text;
    int* value;
    int selection;
    InterfaceFont* highlight;
    InterfaceFont* selected;
    int alignment;
};
struct ChatPlayerRow {
    ScrollDropText base;
    Bitmap ping[4];
    int* latency;
    Bitmap clearance[3];
    int slot;
};
struct ChatMessageRow {
    ScrollText base;
    Bitmap icons[4];
    int type;
};
struct ChatRuleRow {
    ScrollText base;
    int priority;
};
struct ScrollBitmapObject {
    const std::uintptr_t* vtable;
    ScrollBitmapObject* next;
    ScrollBitmapObject* previous;
    NativeRect rect;
    std::uint32_t flags;
    Layer* owner;
    Bitmap bitmaps[4];
};
inline constexpr std::size_t scroll_text_size = sizeof(ScrollText);
inline constexpr std::size_t chat_rule_row_size = sizeof(ChatRuleRow);
inline constexpr std::size_t scroll_drop_text_size = sizeof(ScrollDropText);
inline constexpr std::size_t chat_player_row_size = sizeof(ChatPlayerRow);
inline constexpr std::size_t chat_message_size = sizeof(ChatMessageRow);
inline constexpr std::size_t scroll_bitmap_object_size = sizeof(ScrollBitmapObject);

ScrollText* ConstructScrollText(ScrollText*, void*, InterfaceFont*, const String*);
ScrollText* ConstructRemappedScrollText(ScrollText*, void*, InterfaceFont*, const InterfaceRemap*,
                                                    const String*);
ScrollText* ConstructChatRuleRow(ScrollText*, InterfaceFont*, const InterfaceRemap*, const String*, int priority);
ScrollDropText* ConstructScrollDropText(ScrollDropText*, void*, InterfaceFont* font,
                                                   InterfaceFont* highlight, InterfaceFont* selected,
                                                   const String*, int* value, int selection, int alignment);
ScrollDropText* ConstructRemappedScrollDropText(ScrollDropText*, void*, InterfaceFont*,
                                                           InterfaceFont*, InterfaceFont*, const InterfaceRemap*,
                                                           const String*, int*, int, int);
void DrawScrollText(ScrollText*, void*, const NativePoint*, const NativeRect*, unsigned);
void DrawScrollDropText(ScrollDropText*, void*, const NativePoint*, const NativeRect*, unsigned);
void SelectScrollDropText(ScrollDropText*, void*, const NativePoint*, int);
ScrollText* DeleteScrollText(ScrollText*, void*, unsigned);
ScrollDropText* DeleteScrollDropText(ScrollDropText*, void*, unsigned);
ScrollItem* ConstructChatPlayerRow(void*, const String*, int* value, int* latency, int selection, int slot);
ScrollItem* ConstructChatMessage(void*, void*, InterfaceFont*, const InterfaceRemap*, const String*, int);
ScrollBitmapObject* ConstructScrollBitmapObject(ScrollBitmapObject*, void*, const Bitmap*, const Bitmap*,
                                                            const Bitmap*, const Bitmap*, const NativePoint*);
void InitializeScrollBitmapObject(ScrollBitmapObject*, void*);
void DrawScrollBitmapObject(ScrollBitmapObject*, void*, const NativePoint*, const NativeRect*, unsigned);
int ScrollBitmapObjectHeight(const ScrollBitmapObject*, void*);
int ScrollBitmapObjectWidth(const ScrollBitmapObject*, void*);
ScrollBitmapObject* DeleteScrollBitmapObject(ScrollBitmapObject*, void*, unsigned);

} // namespace dk::mm_instant

namespace dk::mm_instant {

ScrollText* ConstructPlainChatRule(ScrollText*, void*, InterfaceFont*, const String*, int);
ScrollText* ConstructRemappedChatRule(ScrollText*, void*, InterfaceFont*, const InterfaceRemap*, const String*, int);
ScrollItem* ConstructPlainChatMessage(void*, void*, InterfaceFont*, const String*, int);
ScrollItem* ConstructChatPlayer(void*, void*, const String*, int*, int*, int, int);
void InitBoundChatMessage(ScrollItem*, void*);
void DrawBoundChatMessage(ScrollItem*, void*, const NativePoint*, const NativeRect*, unsigned);
ScrollItem* DeleteBoundChatMessage(ScrollItem*, void*, unsigned);
void InitBoundChatPlayer(ScrollItem*, void*);
void DrawBoundChatPlayer(ScrollItem*, void*, const NativePoint*, const NativeRect*, int);
ScrollItem* DeleteBoundChatPlayer(ScrollItem*, void*, unsigned);
ScrollText* DeleteChatText(ScrollText*, void*, unsigned);
void DestroyChatText(ScrollText*, void*);
int ChatTextHeight(ScrollText*, void*);
int ChatTextWidth(ScrollText*, void*);
int CompareChatText(const ScrollText*, void*, const ScrollText*);
int CompareChatRules(const ScrollText*, void*, const ScrollText*);
void SetChatTextFont(ScrollText*, void*, InterfaceFont*);
void SetChatDropTextFonts(ScrollDropText*, void*, InterfaceFont*);

} // namespace dk::mm_instant

#define DK_MM_CHAT_SCROLLTEXT_BINDINGS(X) \
    X(0x00525890U, mm_instant::ConstructPlainChatRule, "MultiMenu:mm_chat.obj") \
    X(0x00525910U, mm_instant::ConstructRemappedChatRule, "MultiMenu:mm_chat.obj") \
    X(0x00525990U, mm_instant::ConstructPlainChatMessage, "MultiMenu:mm_chat.obj") \
    X(0x00525FD0U, mm_instant::ConstructChatMessage, "MultiMenu:mm_chat.obj") \
    X(0x00526620U, mm_instant::DrawBoundChatMessage, "MultiMenu:mm_chat.obj") \
    X(0x00526800U, mm_instant::InitBoundChatMessage, "MultiMenu:mm_chat.obj") \
    X(0x00526960U, mm_instant::ConstructChatPlayer, "MultiMenu:mm_chat.obj") \
    X(0x00527420U, mm_instant::InitBoundChatPlayer, "MultiMenu:mm_chat.obj") \
    X(0x00527490U, mm_instant::DrawBoundChatPlayer, "MultiMenu:mm_chat.obj") \
    X(0x0054DC00U, mm_instant::DeleteChatText, "MultiMenu:mm_chat.obj") \
    X(0x0054DC70U, mm_instant::DestroyChatText, "MultiMenu:mm_chat.obj") \
    X(0x0054DCE0U, mm_instant::DeleteBoundChatMessage, "MultiMenu:mm_chat.obj") \
    X(0x0054DE20U, mm_instant::DeleteBoundChatPlayer, "MultiMenu:mm_chat.obj") \
    X(0x0054DF30U, mm_instant::DestroyChatText, "MultiMenu:mm_chat.obj") \
    X(0x0054E350U, mm_instant::ChatTextHeight, "MultiMenu:mm_chat.obj") \
    X(0x0054E3A0U, mm_instant::ChatTextWidth, "MultiMenu:mm_chat.obj") \
    X(0x0054E3B0U, mm_instant::SetChatTextFont, "MultiMenu:mm_chat.obj") \
    X(0x0054E3C0U, mm_instant::CompareChatText, "MultiMenu:mm_chat.obj") \
    X(0x0054E3E0U, mm_instant::SetChatDropTextFonts, "MultiMenu:mm_chat.obj") \
    X(0x0054E400U, mm_instant::CompareChatRules, "MultiMenu:mm_chat.obj")
