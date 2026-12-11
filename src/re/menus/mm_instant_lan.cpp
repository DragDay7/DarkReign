#include "menus/mm_instant_lan.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "core/dk_structs.h"
#include "render/font.h"
#include "render/graph.h"
#include "editor/me_controls.h"
#include "editor/me_terrain.h"
#include "core/mlstring.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_slider.h"
#include "net/net.h"
#include "net/net_session.h"
#include "core/tlog.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace dk::mm_instant {

namespace {

bool session_rows_changed{};
Layer* game_scroller_storage{};
inline auto& game_scroller() noexcept { return game_scroller_storage; }
Layer* player_scroller_storage{};
inline auto& player_scroller() noexcept { return player_scroller_storage; }
inline auto& fonts() noexcept { return ::dk::mm_instant::active_menu.fonts; }
inline unsigned& latin_font() noexcept { return reinterpret_cast<unsigned&>(::dk::g_latin_fonts); }
inline auto& desktop() noexcept { return ::dk::mm_instant::active_menu.desktop; }
inline auto& main_page() noexcept { return ::dk::mm_instant::lobby_main_page; }
inline auto& menu_palette() noexcept { return ::dk::interface_frame_palette; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }

template<class R = void, class... Args>
R call_slot(void* object, std::size_t offset, Args... args) {
    using Method = R (*)(void*, void*, Args...);
    const auto* table = *static_cast<const std::uintptr_t* const*>(object);
    return reinterpret_cast<Method>(table[offset / 4])(
        object, nullptr, args...);
}

template<class Function>
std::uintptr_t address(Function function) {
    return reinterpret_cast<std::uintptr_t>(function);
}


void add(Layer* parent, void* child) {
    using mm_instant_ui::Object;
    mm_instant_ui::object_add(reinterpret_cast<Object*>(parent), nullptr, static_cast<Object*>(child));
}

void add_label(Layer* page, const char* name, const char* title,
               LayerRect bounds, int font, int alignment) {
    const auto rect = MakeNativeRect(bounds);
    auto* label = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)),
                                       nullptr, name, nullptr, &rect, title,
                                       fonts()[font], alignment);
    add(page, label);
}

struct BitmapArgument {
    String filename{};
    Bitmap bitmap{};

    void construct(const char* asset, LayerRect bounds) {
        ConstructString(&filename, nullptr, asset);
        const auto rect = MakeNativeRect(bounds);
        ConstructBitmap(&bitmap, nullptr, &filename, &rect, 0);
    }

    ~BitmapArgument() {
        DestroyBitmap(&bitmap, nullptr);
        DestroyString(&filename);
    }
};

Layer* construct_scrollbox(const char* name, const char* asset, LayerRect bounds, int item_width) {
    auto* storage = static_cast<Layer*>(AllocateObject(ti_scrollbox_size));
    BitmapArgument background;
    background.construct(asset, bounds);
    const auto rect = MakeNativeRect(bounds);
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, item_width, 20};
    return ConstructTIScrollBox(storage, nullptr, name, nullptr, &background.bitmap, &rect, &cell, 1);
}

TIButton* construct_button(LayerRect bounds, const char* name, const char* title,
                           LayerEvent event, const std::array<const char*, 4>& assets) {
    auto* storage = static_cast<TIButton*>(AllocateObject(ti_button_size));
    const bool arrow = title == 0;
    const int width = arrow ? 16 : 110;
    const int height = arrow ? 16 : 32;
    // Native right-to-left temporaries: active-focus and active share the
    // third sprite, normal-focus uses the second, and normal uses the first.
    BitmapArgument active_focus, active, normal_focus, normal;
    active_focus.construct(assets[0], {2 * width, 0, width, height});
    active.construct(assets[1], {2 * width, 0, width, height});
    normal_focus.construct(assets[2], {width, 0, width, height});
    normal.construct(assets[3], {0, 0, width, height});
    const auto rect = MakeNativeRect(bounds);
    return ConstructTIButton(storage, nullptr, name, event, &rect, &normal.bitmap,
                             &normal_focus.bitmap, &active.bitmap, &active_focus.bitmap,
                             arrow ? nullptr : title, arrow ? nullptr : fonts()[6],
                             arrow ? nullptr : fonts()[7], arrow ? nullptr : fonts()[8]);
}

void initialize_row(ScrollItem*, void*) {} // 00572870
const char* row_tooltip(LanSessionRow*) { return original_data::str_005FE548; }
int compare_rows(LanSessionRow*, void*, const LanSessionRow*) { return 0; }

const auto& row_methods() {
    static const std::array table{
        address(DeleteLanRow), address(initialize_row), address(DrawLanRow), address(LanRowHeight),
        address(LanRowWidth), address(SelectLanRow), address(row_tooltip), address(compare_rows),
    };
    return table;
}

const auto& rect_methods() {
    static const std::array table{address(LoadRect), address(SaveRect)};
    return table;
}

LanSessionRow* first_game() {
    return reinterpret_cast<LanSessionRow*>(reinterpret_cast<ScrollBox*>(game_scroller())->items.first);
}

LanSessionRow* selected_game() {
    auto* row = first_game();
    const int selected = reinterpret_cast<ScrollBox*>(game_scroller())->selected;
    if (selected < 0) return nullptr;
    for (int index = selected; row && index != 0; --index) row = row->next;
    return row;
}

NET_SESSION_DESC* session(LanSessionRow* row) {
    return &row->session;
}

std::uint16_t session_karma(const NET_SESSION_DESC* value) {
    return static_cast<std::uint16_t>(static_cast<std::int16_t>(value->id));
}

void refresh_scroller(Layer* scroller) {
    const auto* rect = scroller ? &scroller->rect : nullptr;
    call_slot(desktop(), 0x78, rect);
}

void draw_row_text(InterfaceFont* font, const NativeRect* clip, int x, int y, const char* caption) {
    const auto& rect = clip->coordinates;
    const GRAPH_CLIP_RECT bounds{rect.x, rect.y, rect.width, rect.height};
    Font_XPrint(x - Font_Width(caption, font->index) / 2, y, caption, 0, font->index,
                font->remap + font->remap_offset, &bounds, Backbuf_GetBackbuffer());
}

template<class... Args>
void format_row_text(String* result, const char* key, const char* fallback, Args... args) {
    const char* format = MLString_KeyLookupPtrDef(key, 1, fallback);
    if constexpr (sizeof...(args) == 0) {
        ConstructString(result, nullptr, format);
    } else {
        char caption[0x200];
        (std::sprintf)(caption, format, args...);
        ConstructString(result, nullptr, caption);
    }
}

} // namespace

void InitLanPageEntry(Layer* backdrop) {
    auto* page = ConstructBitmapLayer(AllocateObject(sizeof(BitmapLayer)), original_data::str_0060BA74, original_data::str_0060BA68,
                                      {0, 0, 640, 480}, {0, 0, 0, 0});
    lan_setup_page = page;
    add(backdrop, page);
    page->flags &= ~0x2000U;

    add_label(page, "LanDiscoveryTitle", "Local Network Discovery", {160, 0, 320, 20}, 0, 1);
    add_label(page, original_data::str_0060BAC4, original_data::str_0060BAAC, {34, latin_font() ? 81 : 87, 100, 20}, 1, 0);
    add_label(page, original_data::str_0060BAE0, original_data::str_0060BAD0, {462, latin_font() ? 81 : 87, 100, 20}, 1, 0);

    auto* games = construct_scrollbox(original_data::str_0060BAF8, original_data::str_0060BAEC, {39, 105, 358, 261}, 360);
    add(page, games);
    game_scroller() = games;
    const auto slider_rect = MakeNativeRect({396, 102, 15, 261});
    auto* slider = ConstructTISlider(static_cast<Layer*>(AllocateObject(slider_size)), nullptr,
                                    original_data::str_0060BB08, nullptr, &slider_rect, 1,
                                    nullptr, nullptr, nullptr, nullptr);
    ScrollBoxAddVerticalSlider(games, nullptr, slider);
    auto* up = construct_button({0, 0, 0, 0}, original_data::str_0060BB3C, 0, nullptr,
                                {original_data::str_0060BB1C, original_data::str_0060BB24, original_data::str_0060BB2C, original_data::str_0060BB34});
    SliderAddDecreaseButton(slider, nullptr, up);
    auto* down = construct_button({0, 0, 0, 0}, original_data::str_0060BB70, 0, nullptr,
                                  {original_data::str_0060BB40, original_data::str_0060BB4C, original_data::str_0060BB58, original_data::str_0060BB64});
    SliderAddIncreaseButton(slider, nullptr, down);
    reinterpret_cast<ScrollBox*>(games)->state |= 0x100U;

    auto* players = construct_scrollbox(original_data::str_0060BB80, original_data::str_0060BB74, {466, 105, 130, 261}, 130);
    add(page, players);
    player_scroller() = players;
    reinterpret_cast<ScrollBox*>(players)->state |= 0x100U;

    // The arrows capture the incoming press offset; the four menu buttons
    // capture (0,1). The stock epilogue resets it to (0,0), not its old value.
    const ButtonPoint pressed{nullptr, 0, 1};
    SetTIButtonPressOffset(&pressed, nullptr);
    add(page, construct_button({393, 414, 110, 32}, original_data::str_0060BBD0, original_data::str_0060BB94, LanCreateGame,
                               {original_data::str_0060BBA0, original_data::str_0060BBAC, original_data::str_0060BBB8, original_data::str_0060BBC4}));
    add(page, construct_button({506, 414, 110, 32}, original_data::str_0060BC18, original_data::str_0060BBDC, LanJoinGame,
                               {original_data::str_0060BBE8, original_data::str_0060BBF4, original_data::str_0060BC00, original_data::str_0060BC0C}));
    add(page, construct_button({27, 414, 110, 32}, original_data::str_0060BC60, original_data::str_0060BC20, LanPreviousMenu,
                               {original_data::str_0060BC30, original_data::str_0060BC3C, original_data::str_0060BC48, original_data::str_0060BC54}));
    add(page, construct_button({140, 414, 110, 32}, original_data::str_0060BCA4, original_data::str_0060BC68, LanMainMenu,
                               {original_data::str_0060BC74, original_data::str_0060BC80, original_data::str_0060BC8C, original_data::str_0060BC98}));
    const ButtonPoint reset{nullptr, 0, 0};
    SetTIButtonPressOffset(&reset, nullptr);
}

void InitLanPage(Layer* backdrop) {
    InitLanPageEntry(backdrop);
}

LanSessionRow* ConstructLanRow(LanSessionRow* row, void*, InterfaceFont* font,
                               const NET_SESSION_DESC* value) {
    row->methods = row_methods().data();
    row->next = nullptr;
    row->previous = nullptr;
    row->rect.vtable = rect_methods().data();
    row->rect.coordinates.width = 360;
    row->rect.coordinates.height = 20;
    row->flags = (row->flags & ~3U) | 4U;
    row->owner = nullptr;
    row->font = font;
    row->stale = 0;
    row->session = *value;
    return row;
}

void DrawLanRow(LanSessionRow* row, void*, const NativePoint* offset, const NativeRect* clip, int flags) {
    const auto& bounds = clip->coordinates;
    const int x = bounds.x + offset->x;
    const int y = bounds.y + offset->y;
    if (flags & 3) {
        const int left = std::max(bounds.x, x);
        const int top = std::max(bounds.y, y);
        const int right = x + std::min(row->rect.coordinates.width, bounds.width - offset->x - 1);
        const int bottom = y + std::min(row->rect.coordinates.height, bounds.height - offset->y - 1);
        const auto colour = menu_palette()[flags & 2 ? 0 : flags & 1 ? 3 : 4];
        Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, left, top,
                           right - left + 1, bottom - top + 1, colour);
    }
    auto* game = session(row);
    const auto* name = ::dk::NET_SESSION_session_name(game);
    draw_row_text(row->font, clip, x + 63, y + 5, name);

    String players{};
    format_row_text(&players, original_data::str_0060B9F8, original_data::str_0060B9E8,
                    ::dk::NET_SESSION_session_players(game));
    draw_row_text(row->font, clip, x + 162, y + 5, players.data);
    String status{};
    if (::dk::NET_SESSION_session_inprogress(game)) {
        format_row_text(&status, original_data::str_0060BA1C, original_data::str_0060BA0C);
    } else {
        format_row_text(&status, original_data::str_0060BA50, original_data::str_0060BA38);
    }
    draw_row_text(row->font, clip, x + 280, y + 5, status.data);
    DestroyString(&status);
    DestroyString(&players);
}

void SelectLanRow(LanSessionRow* row, void*, const NativePoint*, int event) {
    if (event != 3) return;
    ::dk::NET_SESSION_player_reset(session(row), 2000);
    const auto search = &::dk::NET_SESSION_player_search;
    while (!search()) ::dk::NET_poll();
    call_slot(player_scroller(), 0x60);
    ::dk::NET_SESSION_player_search_enum(LanPlayerList);
    refresh_scroller(player_scroller());
}

void LanPlayerList(NET_PLAYER* player) {
    auto* row = static_cast<ScrollText*>(AllocateObject(scroll_text_size));
    if (row) {
        String label;
        ConstructString(&label, nullptr, player->name);
        row = ConstructScrollText(row, nullptr, fonts()[4], &label);
        DestroyString(&label);
    }
    call_slot(player_scroller(), 0x4C, row);
}

int LanStart() {
    if (!::dk::NET_init(1)) return 0;
    SetMenuPoll(LanPoll);
    call_slot(game_scroller(), 0x60);
    call_slot(player_scroller(), 0x60);
    ::dk::NET_SESSION_reset();
    return 1;
}

int LanFinish() {
    ::dk::NET_done();
    SetMenuPoll(nullptr);
    return 1;
}

void LanPoll(Mouse*) {
    ::dk::NET_poll();
    if (::dk::NET_SESSION_search()) {
        ::dk::NET_SESSION_reset();
    }
    session_rows_changed = false;
    auto* selected = selected_game();
    for (auto* row = first_game(); row; row = row->next) row->stale = 1;
    ::dk::NET_SESSION_enum(LanSessionList);
    for (auto* row = first_game(); row;) {
        auto* next = row->next;
        if (row->stale) {
            if (row == selected) {
                ScrollBoxSetSelectedIndex(game_scroller(), nullptr, -1);
                selected = nullptr;
            }
            ScrollBoxRemoveItem(game_scroller(), nullptr, reinterpret_cast<ScrollItem*>(row));
            session_rows_changed = true;
        }
        row = next;
    }
    if (session_rows_changed) {
        if (selected) ScrollBoxSetSelectedItem(game_scroller(), nullptr, reinterpret_cast<ScrollItem*>(selected));
        game_scroller()->flags |= 0x200U;
        refresh_scroller(game_scroller());
    }
}

void LanSessionList(NET_SESSION_DESC* value) {
    const auto karma = session_karma(value);
    bool found = false;
    for (auto* row = first_game(); row; row = row->next) {
        if (session_karma(session(row)) == karma) {
            const auto& old = row->session;
            // Refresh only for displayed changes; always keep the latest join descriptor.
            if (std::strncmp(old.name, value->name, sizeof(old.name)) != 0 ||
                static_cast<int>(old.players) != static_cast<int>(value->players) ||
                NET_SESSION_session_inprogress(&old) != NET_SESSION_session_inprogress(value)) {
                session_rows_changed = true;
            }
            row->session = *value;
            row->stale = 0;
            found = true;
        }
    }
    if (!found) {
        auto* row = static_cast<LanSessionRow*>(AllocateObject(sizeof(LanSessionRow)));
        if (!row) return;
        ConstructLanRow(row, nullptr, fonts()[4], value);
        ScrollBoxInsertItem(game_scroller(), nullptr, reinterpret_cast<ScrollItem*>(row));
        session_rows_changed = true;
    }
}

int LanCreateGame(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12 || !EnforceMenuCd(nullptr)) return 0;
    char name[0x40];
    (std::sprintf)(
        name, original_data::str_0060BCAC, ::dk::NET_SESSION_console_get_name());
    if (!::dk::NET_SESSION_create(name, 1, 0, original_data::str_0060BCB8)) {
        log_file() = original_data::str_0060BCBC;
        log_line() = 0x1FE;
        tlog(1, original_data::str_0060BCEC);
    }
    SetMenuPoll(nullptr);
    ShowMenuChatFrom(lan_setup_page);
    return 0;
}

int LanJoinGame(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12) return 0;
    auto* row = selected_game();
    if (!row) return 0;
    auto* game = session(row);
    if (::dk::NET_SESSION_session_inprogress(game)) {
        MenuPopupError(ActiveMenu(), original_data::str_0060BD18, original_data::str_0060BD04);
    } else if (!::dk::NET_SESSION_join(game, original_data::str_0060BD28)) {
        MenuPopupError(ActiveMenu(), original_data::str_0060BD40, original_data::str_0060BD2C);
    } else {
        SetMenuPoll(nullptr);
        ShowMenuChatFrom(lan_setup_page);
    }
    return 0;
}

int LanPreviousMenu(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        LanFinish();
        DesktopSetInvisible(desktop(), lan_setup_page);
        DesktopSetVisible(desktop(), main_page());
    }
    return 0;
}

int LanMainMenu(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) {
        LanFinish();
        ExitMenuFrom(lan_setup_page);
    }
    return 0;
}

LanSessionRow* DeleteLanRow(LanSessionRow* row, void*, unsigned flags) {
    static const std::array base_methods{
        address(me_terrain::DeleteListNode), address(me_terrain::DeleteTerrainName),
        std::uintptr_t{}, address(LoadObjectRect), address(SaveObjectRect),
        address(me::DeleteMenuBar), address(mm_instant_ui::object_event), address(mm_instant_ui::object_disable),
    };
    row->methods = base_methods.data();
    if (flags & 1U) DeleteObject(row);
    return row;
}

int LanRowWidth(const LanSessionRow*) { return 360; }
int LanRowHeight(const LanSessionRow*) { return 20; }

} // namespace dk::mm_instant
