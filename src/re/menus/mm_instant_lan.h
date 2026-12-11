#pragma once

#include "menus/mm_instant_scrollbox.h"
#include "net/net_session.h"

#include <cstddef>

namespace dk {
struct NET_PLAYER;
}

namespace dk::mm_instant {

struct LanSessionRow {
    const std::uintptr_t* methods;
    LanSessionRow* next;
    LanSessionRow* previous;
    NativeRect rect;
    std::uint32_t flags;
    Layer* owner;
    InterfaceFont* font;
    int stale;
    NET_SESSION_DESC session;
};

static_assert(offsetof(LanSessionRow, owner) == offsetof(ScrollItem, owner));
static_assert(offsetof(LanSessionRow, font) >= sizeof(ScrollItem));

void InitLanPage(Layer* backdrop);
void InitLanPageEntry(Layer* backdrop); // 00572C40

// Source child-control dependencies. These are native-layout operations,
// not gateways to the original executable.
Layer* ConstructTIScrollBox(Layer*, void*, const char*, LayerEvent,
                                      const Bitmap*, const NativeRect*, const ButtonPoint*, int);
Layer* ConstructTISlider(Layer*, void*, const char*, LayerEvent,
                                   const NativeRect*, int orientation, int*, int*, int*, int*);
void ScrollBoxAddVerticalSlider(Layer*, void*, Layer* slider); // 005A1F50
void SliderAddDecreaseButton(Layer*, void*, TIButton*); // 005A2D50
void SliderAddIncreaseButton(Layer*, void*, TIButton*); // 005A2BE0

LanSessionRow* ConstructLanRow(LanSessionRow*, void*, InterfaceFont*, const NET_SESSION_DESC*);
void DrawLanRow(LanSessionRow*, void*, const NativePoint*, const NativeRect*, int);
void SelectLanRow(LanSessionRow*, void*, const NativePoint*, int);
void LanPlayerList(NET_PLAYER*);
int LanStart();
int LanFinish();
void LanPoll(Mouse*);
void LanSessionList(NET_SESSION_DESC*);
int LanCreateGame(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int LanJoinGame(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int LanPreviousMenu(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int LanMainMenu(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
LanSessionRow* DeleteLanRow(LanSessionRow*, void*, unsigned);
int LanRowWidth(const LanSessionRow*);
int LanRowHeight(const LanSessionRow*);

} // namespace dk::mm_instant

#define DK_MM_LAN_RUNTIME_BINDINGS(X) \
    X(0x005727A0U, mm_instant::ConstructLanRow, "MultiMenu:Mm_ipx.obj") \
    X(0x00572880U, mm_instant::DrawLanRow, "MultiMenu:Mm_ipx.obj") \
    X(0x00572AF0U, mm_instant::SelectLanRow, "MultiMenu:Mm_ipx.obj") \
    X(0x00572B60U, mm_instant::LanPlayerList, "MultiMenu:Mm_ipx.obj") \
    X(0x00575150U, mm_instant::LanStart, "MultiMenu:Mm_ipx.obj") \
    X(0x005751A0U, mm_instant::LanFinish, "MultiMenu:Mm_ipx.obj") \
    X(0x005751C0U, mm_instant::LanPoll, "MultiMenu:Mm_ipx.obj") \
    X(0x005752B0U, mm_instant::LanSessionList, "MultiMenu:Mm_ipx.obj") \
    X(0x00575420U, mm_instant::LanCreateGame, "MultiMenu:Mm_ipx.obj") \
    X(0x005754F0U, mm_instant::LanJoinGame, "MultiMenu:Mm_ipx.obj") \
    X(0x005755D0U, mm_instant::LanPreviousMenu, "MultiMenu:Mm_ipx.obj") \
    X(0x00575620U, mm_instant::LanMainMenu, "MultiMenu:Mm_ipx.obj") \
    X(0x00575680U, mm_instant::DeleteLanRow, "MultiMenu:Mm_ipx.obj") \
    X(0x005756F0U, mm_instant::LanRowWidth, "MultiMenu:Mm_ipx.obj") \
    X(0x00575700U, mm_instant::LanRowHeight, "MultiMenu:Mm_ipx.obj")
