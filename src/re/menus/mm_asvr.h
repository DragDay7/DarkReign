#pragma once

#include "menus/mm_instant_button.h"

namespace dk {
struct NET_SERVER_INFO;
}
namespace dk::mm_instant {
struct ServerRow;
ServerRow* ConstructServerRow(ServerRow*, void*, InterfaceFont*, const NET_SERVER_INFO*);
void DrawServerRow(ServerRow*, void*, const NativePoint*, const NativeRect*, int);
ServerRow* DeleteServerRow(ServerRow*, void*, unsigned);
int ServerRowWidth(ServerRow*, void*);
int ServerRowHeight(ServerRow*, void*);
int MM_anetsvr_start();
int MM_anetsvr_finish();
void MM_anetsvr_poll(Mouse*);
void MM_anetsvr_cb(NET_SERVER_INFO*);
int MM_anetsvr_connect(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anetsvr_back(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anetsvr_main(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
}

#define DK_MM_ASVR_BINDINGS(X) \
    X(0x00575710U, mm_instant::ConstructServerRow, "MultiMenu:Mm_asvr.obj") \
    X(0x00575960U, mm_instant::DrawServerRow, "MultiMenu:Mm_asvr.obj") \
    X(0x00577C40U, mm_instant::MM_anetsvr_start, "MultiMenu:Mm_asvr.obj") \
    X(0x00577CA0U, mm_instant::MM_anetsvr_finish, "MultiMenu:Mm_asvr.obj") \
    X(0x00577CC0U, mm_instant::MM_anetsvr_poll, "MultiMenu:Mm_asvr.obj") \
    X(0x00577CE0U, mm_instant::MM_anetsvr_cb, "MultiMenu:Mm_asvr.obj") \
    X(0x00578070U, mm_instant::MM_anetsvr_connect, "MultiMenu:Mm_asvr.obj") \
    X(0x00578150U, mm_instant::MM_anetsvr_back, "MultiMenu:Mm_asvr.obj") \
    X(0x005781F0U, mm_instant::MM_anetsvr_main, "MultiMenu:Mm_asvr.obj") \
    X(0x00578250U, mm_instant::DeleteServerRow, "MultiMenu:Mm_asvr.obj") \
    X(0x00578300U, mm_instant::ServerRowWidth, "MultiMenu:Mm_asvr.obj") \
    X(0x00578310U, mm_instant::ServerRowHeight, "MultiMenu:Mm_asvr.obj")
