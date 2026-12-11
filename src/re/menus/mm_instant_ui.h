#pragma once

namespace dk {

namespace mm_instant_ui {

struct Object;
struct Mouse;
struct Rect;


// Virtual member replacements use ECX for this and an unused EDX argument.
// The remaining arguments and stack cleanup are those of the pinned thiscall.
using EventHandler = int (*)(Object*, int, Mouse*);
void object_disable(Object*, void*);
void object_enable(Object*, void*);
void object_set_invisible(Object*, void*);
void object_event(Object*, void*, int event, Mouse*);
void object_update(Object*, void*, Object** route, int event, Mouse*);
void object_draw(Object*, void*, const Rect*);
int object_is_hidden(Object*, void*);
void object_add(Object*, void*, Object* child);
void object_push(Object*, void*, Object* child);
void object_dirty_children(Object*, void*);
void scrollbox_update(Object*, void*, Object** route, int event, Mouse*);
void scrollbox_scroll(Object*, void*, int dx, int dy);
void scrollbox_hover(Object*, void*, Mouse*);
void scrollbox_leave(Object*, void*);
void scrollbox_item_event(Object*, void*, Object* item, const Mouse*, int event);
void scrollbox_tooltip(Object*, void*);
void scrollbox_select(Object*, void*, int extend, Mouse*, int event);
void button_update(Object*, void*, Object** route, int event, Mouse*);
void dropdown_update(Object*, void*, Object** route, int event, Mouse*);

template<int Colour> int update_colour(Object*, int event, Mouse*);
void ChangeChatColour(int colour);
int update_give_money(Object*, int event, Mouse*);
int update_handicap(Object*, int event, Mouse*);
int update_fog_style(Object*, int event, Mouse*);
int update_available_locations(Object*, int event, Mouse*);
int update_credits(Object*, int event, Mouse*);
int update_starting_units(Object*, int event, Mouse*);
int update_show_map(Object*, int event, Mouse*);
int update_max_players(Object*, int event, Mouse*);
int update_tech_level(Object*, int event, Mouse*);

} // namespace mm_instant_ui
} // namespace dk
