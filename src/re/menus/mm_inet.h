#pragma once

#include "menus/mm_instant_button.h"
#include "menus/mm_instant_scrollbox.h"

namespace dk::mm_instant {
struct InternetRow {
    ScrollItem base;
    InterfaceFont* font;
    int x, y;
    String name, ip;
};
InternetRow* ConstructInternetRow(InternetRow*, void*, InterfaceFont*, String, String);
void internet_row_draw(InternetRow*, void*, const NativePoint*, const NativeRect*, int);
InternetRow* internet_row_delete(InternetRow*, void*, unsigned);
int internet_row_height(InternetRow*, void*);
int internet_row_width(InternetRow*, void*);
int internet_row_less(const InternetRow*, void*, const InternetRow*);
void MM_internet_update_player_list();
int MM_internet_start();
int MM_internet_finish();
int MM_internet_create(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_join(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_add(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_edit(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_delete(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_accept(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_cancel(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_back(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_internet_main(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
}

#define DK_MM_INET_BINDINGS(X) \
    X(0x0054E7E0U, mm_instant::ConstructInternetRow, "MultiMenu:Mm_inet.obj") \
    X(0x0054E980U, mm_instant::internet_row_draw, "MultiMenu:Mm_inet.obj") \
    X(0x00552AA0U, mm_instant::MM_internet_update_player_list, "MultiMenu:Mm_inet.obj") \
    X(0x00552BD0U, mm_instant::MM_internet_start, "MultiMenu:Mm_inet.obj") \
    X(0x00552C30U, mm_instant::MM_internet_create, "MultiMenu:Mm_inet.obj") \
    X(0x00552CF0U, mm_instant::MM_internet_join, "MultiMenu:Mm_inet.obj") \
    X(0x00552E10U, mm_instant::MM_internet_add, "MultiMenu:Mm_inet.obj") \
    X(0x00552FB0U, mm_instant::MM_internet_edit, "MultiMenu:Mm_inet.obj") \
    X(0x00553130U, mm_instant::MM_internet_delete, "MultiMenu:Mm_inet.obj") \
    X(0x005531A0U, mm_instant::MM_internet_accept, "MultiMenu:Mm_inet.obj") \
    X(0x00553320U, mm_instant::MM_internet_cancel, "MultiMenu:Mm_inet.obj") \
    X(0x00553470U, mm_instant::MM_internet_back, "MultiMenu:Mm_inet.obj") \
    X(0x005534C0U, mm_instant::MM_internet_main, "MultiMenu:Mm_inet.obj") \
    X(0x00553520U, mm_instant::internet_row_delete, "MultiMenu:Mm_inet.obj") \
    X(0x005535B0U, mm_instant::internet_row_width, "MultiMenu:Mm_inet.obj") \
    X(0x005535C0U, mm_instant::internet_row_height, "MultiMenu:Mm_inet.obj") \
    X(0x005535D0U, mm_instant::internet_row_less, "MultiMenu:Mm_inet.obj")

#define DK_MM_INET_RECOVERED_BINDINGS(X) \
    X(0x00552C00U, mm_instant::MM_internet_finish, "MultiMenu:Mm_inet.obj")
