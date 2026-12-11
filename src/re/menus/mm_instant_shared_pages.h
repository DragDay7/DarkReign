#pragma once

#include "platform/dk_platform.h"
#include "menus/mm_instant_chat_state.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrollbox.h"

#include <cstring>

namespace dk::mm_instant {
void PopulateInternetRoster();
}

namespace dk::mm_instant::transport {

template<class Fn, class Object> Fn method(Object* object, unsigned offset) {
    return reinterpret_cast<Fn>((*reinterpret_cast<const std::uintptr_t* const*>(object))[offset / 4]);
}

inline Desktop* desktop() { return ::dk::mm_instant::active_menu.desktop; }

inline void set_poll(DesktopMousePoll poll) { SetMenuPoll(poll); }

inline void refresh(const NativeRect* rect = nullptr) {
    using Refresh = void (*)(Desktop*, void*, const NativeRect*);
    auto* active = desktop();
    method<Refresh>(active, 0x78)(active, nullptr, rect);
}

inline void visibility(Layer* page, bool show) {
    using Visibility = void (*)(Desktop*, void*, Layer*);
    auto* active = desktop();
    method<Visibility>(active, show ? 0x6C : 0x70)(active, nullptr, page);
}

inline void go_to(Layer* from, Layer* const& to) {
    visibility(from, false);
    visibility(to, true);
}

inline void go_to_main(Layer* page) {
    ExitMenuFrom(page);
}

inline void go_to_chat(Layer* const& page) {
    ChatStart();
    chat_lobby.return_page = page;
    go_to(page, chat_lobby.page);
}

inline ScrollItem* selected_row(Layer* box) {
    const auto& scroll = *reinterpret_cast<const ScrollBox*>(box);
    auto* row = scroll.items.first;
    for (int index = scroll.selected; row && index > 0; --index) row = row->next;
    if (scroll.selected < 0) return nullptr;
    return row;
}

inline void assign_text(String& target, const char* value) {
    String result;
    AssignString(&target, nullptr, &result, value);
    DestroyString(&result);
}

inline void set_edit(Edit* edit, const char* value, bool enabled) {
    std::memcpy(edit->text, value, std::strlen(value) + 1U);
    if (edit->backing) assign_text(*edit->backing, value);
    edit->caret = 0;
    method<decltype(&DrawEdit)>(edit, 0x20)(edit, nullptr, nullptr);
    method<void (*)(Edit*, void*)>(edit, enabled ? 0x0C : 0x08)(edit, nullptr);
}

inline bool enforce_cd() {
    return EnforceMenuCd(&::dk::mm_instant::active_menu) != 0;
}

} // namespace dk::mm_instant::transport
