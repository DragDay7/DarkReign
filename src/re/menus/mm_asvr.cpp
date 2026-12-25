#include "menus/mm_asvr.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>

#include "render/backbuf.h"
#include "core/dk_imports.h"
#include "render/font.h"
#include "render/graph.h"
#include "menus/mm_anet.h"
#include "menus/mm_instant_shared_pages.h"
#include "net/net.h"
#include "net/net_server.h"
#include "net/net_session.h"
#include "core/tactics.h"
#include "io/tftact.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace dk::mm_instant {

struct ServerRow {
    ScrollItem base;
    InterfaceFont* font;
    Bitmap bitmaps[3];
    NET_SERVER_INFO server;
};

namespace {
using namespace transport;
auto& page = ::dk::mm_instant::transport_pages.server_page;
auto& list = ::dk::mm_instant::transport_pages.server_list;

void row_init(ServerRow*, void*) {} // 00575950
void row_select(ServerRow*, void*, const NativePoint*, int) {}
const char* row_tip(ServerRow*, void*) { return original_data::str_005FE548; }
int row_less(ServerRow*, void*, ServerRow*) { return 0; }

template<class F> std::uintptr_t address(F fn) { return reinterpret_cast<std::uintptr_t>(fn); }

int ping(const NET_SERVER_INFO* server) {
    return ::dk::NET_SERVER_ping(server);
}
} // namespace

ServerRow* ConstructServerRow(ServerRow* row, void*, InterfaceFont* font,
                                        const NET_SERVER_INFO* server) {
    static const std::array table{
        address(LoadRect), address(SaveRect), address(DeleteServerRow), address(row_init),
        address(DrawServerRow), address(ServerRowHeight), address(ServerRowWidth),
        address(row_select), address(row_tip), address(row_less),
    };
    row->base.vtable = table.data() + 2;
    row->base.next = row->base.previous = nullptr;
    row->base.flags = (row->base.flags & ~3U) | 4U;
    row->base.rect.vtable = table.data();
    row->base.rect.coordinates.width = 360;
    row->base.rect.coordinates.height = 20;
    row->font = font;
    for (auto& bitmap : row->bitmaps) {
        const auto flags = bitmap.flags & ~3U;
        bitmap = {};
        bitmap.rect.vtable = BitmapVtable();
        bitmap.flags = flags;
        bitmap.remap = ::dk::palette_remaps;
    }
    row->server = *server;
    return row;
}

void DrawServerRow(ServerRow* row, void*, const NativePoint* point,
                               const NativeRect* bounds, int state) {
    if (!row->font) return;
    const auto& clip = bounds->coordinates;
    const int x = clip.x + point->x;
    const int y = clip.y + point->y;
    auto* back = ::dk::Backbuf_GetBackbuffer();
    if (!back) return;
    if (state & 3) {
        const int left = (std::max)(x, clip.x);
        const int top = (std::max)(y, clip.y);
        const int right = x + (std::min)(row->base.rect.coordinates.width, clip.width - point->x);
        const int bottom = y + (std::min)(row->base.rect.coordinates.height, clip.height - point->y);
        const auto* colors = ::dk::interface_frame_palette;
        ::dk::Graph_BmpFilledBox(
            back, nullptr, nullptr, left, top, right - left, bottom - top, colors[state & 2 ? 0 : 3]);
    }
    const GRAPH_CLIP_RECT region{clip.x, clip.y, clip.width, clip.height};
    auto draw = [&](const char* label, int center) {
        const auto* font = row->font;
        const int width = ::dk::Font_Width(label, font->index);
        ::dk::Font_XPrint(x + center - width / 2, y + 5, label,
            0, font->index, font->remap + font->remap_offset, &region, back);
    };
    draw(::dk::NET_SERVER_name(&row->server), 101);
    char buffer[51];
    const auto format = &std::sprintf;
    format(buffer, original_data::str_0060BD4C, ping(&row->server));
    draw(buffer, 300);
    format(buffer, original_data::str_0060BD54, ::dk::NET_SERVER_packet_loss(&row->server));
    draw(buffer, 340);
    format(buffer, original_data::str_0060BD5C, ::dk::NET_SERVER_session_users(&row->server));
    draw(buffer, 240);
}

ServerRow* DeleteServerRow(ServerRow* row, void*, unsigned flags) {
    for (int i = 2; i >= 0; --i) DestroyBitmap(&row->bitmaps[i], nullptr);
    if (flags & 1) DeleteObject(row);
    return row;
}

int ServerRowWidth(ServerRow*, void*) { return 360; }
int ServerRowHeight(ServerRow*, void*) { return 20; }

int MM_anetsvr_start() {
    if (!desktop() || !page || !list || !::dk::NET_multiplay() || g_server_topology != 0) return 0;
    ScrollBoxClear(list, nullptr);
    ::dk::NET_SERVER_init();
    ::dk::NET_SERVER_reset();
    set_poll(MM_anetsvr_poll);
    auto* label = ::dk::mm_instant::transport_pages.server_label;
    if (label) {
        char name[sizeof(network_identity.server_name)]{};
        std::strncpy(name, network_identity.server_name, sizeof(name) - 1);
        SetStaticLabelText(label, nullptr, name);
        refresh(&label->base.rect);
    }
    return 1;
}

int MM_anetsvr_finish() {
    ::dk::NET_SERVER_done();
    set_poll(anet_page::MM_anet_lobby_entered() ? anet_page::MM_anet_poll : nullptr);
    return 1;
}

void MM_anetsvr_poll(Mouse*) {
    if (!desktop() || !page || !list || !::dk::NET_multiplay()) return;
    ::dk::NET_poll();
    ::dk::NET_SERVER_search();
    ::dk::NET_SERVER_enum(MM_anetsvr_cb);
}

void MM_anetsvr_cb(NET_SERVER_INFO* server) {
    auto* box = list;
    if (!server || !box || !page || !desktop()) return;
    for (auto* item = reinterpret_cast<ScrollBox*>(box)->items.first; item; item = item->next) {
        auto* row = reinterpret_cast<ServerRow*>(item);
        if (std::strcmp(row->server.name, server->name) != 0) continue;
        if (ping(server) != ping(&row->server)) {
            row->server = *server;
            row->base.flags |= 4U;
            refresh(&row->base.rect);
        }
        return;
    }
    auto* row = static_cast<ServerRow*>(AllocateObject(sizeof(ServerRow)));
    ScrollBoxAddItem(box, nullptr, row ? &ConstructServerRow(row, nullptr,
        ::dk::mm_instant::active_menu.fonts[4], server)->base : nullptr);
}

int MM_anetsvr_connect(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12 || !desktop() || !page || !list || !transport_pages.online_page) return 0;
    auto* row = reinterpret_cast<ServerRow*>(selected_row(list));
    if (!row) {
        ShowChatPlayMessage(original_data::str_0060BF9C, original_data::str_0060BF80);
        return 0;
    }
    char selected[sizeof(network_identity.server_name)]{};
    const auto length = std::strlen(row->server.name);
    if (!length || length >= sizeof(selected)) return 0;
    std::memcpy(selected, row->server.name, length + 1);
    anet_page::MM_anet_finish();
    char previous[sizeof(selected)];
    std::memcpy(previous, network_identity.server_name, sizeof(previous));
    std::memcpy(network_identity.server_name, selected, sizeof(selected));
    const int result = anet_page::MM_anet_start_selected_server();
    if (result == 1) {
        Textfile_ModifyActiveNetServer(selected);
        Textfile_ClearActiveNetServerScan();
        network_identity.scan_servers = 0;
        ::dk::NET_SERVER_done();
        go_to(page, ::dk::mm_instant::transport_pages.online_page);
    } else {
        std::memcpy(network_identity.server_name, previous, sizeof(previous));
        if (!Tactics_WindowCloseRequested() && !MM_anetsvr_start() && lobby_main_page)
            go_to(page, lobby_main_page);
    }
    return 0;
}

int MM_anetsvr_back(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12 || !desktop() || !page) return 0;
    const bool return_to_lobby = ::dk::NET_SESSION_connected() && anet_page::MM_anet_lobby_entered();
    MM_anetsvr_finish();
    if (!return_to_lobby) anet_page::MM_anet_finish();
    auto* destination = return_to_lobby ? transport_pages.online_page : lobby_main_page;
    if (destination) go_to(page, destination);
    return 0;
}

int MM_anetsvr_main(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12 && desktop() && page) {
        MM_anetsvr_finish();
        anet_page::MM_anet_finish();
        go_to_main(page);
    }
    return 0;
}
} // namespace dk::mm_instant
