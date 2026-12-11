#include "menus/mm_instant_desktop_live.h"
#include "core/dk_globals.h"
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include "platform/dk_platform_posix.h"
#include "platform/handheld_input.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_slider.h"
#include "menus/mm_instant_chat_start.h"
#include "platform/sdl_input.h"
#include <algorithm>
#include <tuple>
#include <utility>
#include <vector>
#endif

#include "render/backbuf.h"
#include "render/bmp.h"
#include "render/cursor.h"
#include "core/debug.h"
#include "render/font.h"
#include "render/graph.h"
#include "platform/key.h"
#include "core/mlstring.h"
#include "menus/mm_instant_config.h"
#include "menus/mm_instant_layers.h"
#include "platform/mouse.h"
#include "core/tactics.h"
#include "core/tlog.h"
#include "core/utils.h"

#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>

namespace dk::mm_instant {
namespace {

template<class Function>
std::uintptr_t slot(Function function) {
    return reinterpret_cast<std::uintptr_t>(function);
}


int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int subtract(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

const std::uintptr_t* tree_table();

// LTree<IObj> scalar deleting destructor, also the TIDesktop extension at +98.
Desktop* delete_tree(Desktop* desktop, void*, unsigned flags) {
    DestroyDesktopTree(desktop, nullptr);
    if (flags & 1U) DeleteObject(desktop);
    return desktop;
}

const std::uintptr_t* tree_table() {
    // 005B3850
    static const std::array table{slot(delete_tree)};
    return table.data();
}

// IPoint base of each of the three embedded IMouse records.
struct Point {
    const std::uintptr_t* table;
    int x, y;
};

int load_point(Point* point, void*, ConfigTree* config, const char* key) {
    ConfigPush(config, nullptr, key ? key : "Point");
    ConfigReadInt(config, nullptr, "x", &point->x);
    ConfigReadInt(config, nullptr, "y", &point->y);
    return 1;
}

int save_point(const Point* point, void*, ConfigTree* config, const char* key) {
    ConfigPush(config, nullptr, key ? key : "Point");
    ConfigWriteInt(config, nullptr, "x", &point->x);
    ConfigWriteInt(config, nullptr, "y", &point->y);
    return 1;
}

const std::uintptr_t* point_table() {
    // 005B26A8
    static const std::array table{slot(load_point), slot(save_point)};
    return table.data();
}

const std::uintptr_t* mouse_table() {
    // 005B28C0: inherits both IPoint slots without overrides.
    static const std::array table{slot(load_point), slot(save_point)};
    return table.data();
}

const std::uintptr_t* rect_table() {
    return MakeNativeRect({}).vtable;
}

template<auto Function>
void config_file(void* config, void*) {
    Function(static_cast<ConfigTree*>(config), nullptr);
}

template<auto Function>
void config_key(void* config, void*, const char* key) {
    Function(static_cast<ConfigTree*>(config), nullptr, key);
}

template<auto Function>
void config_integer(void* config, void*, const char* key, int* value) {
    Function(static_cast<ConfigTree*>(config), nullptr, key, value);
}

const DesktopSettingsServices settings{
    config_file<ConfigLoadFile>, config_file<ConfigSaveFile>, config_key<ConfigPush>,
    config_file<ConfigPop>, config_integer<ConfigReadInt>, config_integer<ConfigWriteInt>,
};

const DesktopBitmapServices bitmap_io{Utils_MakeFN, BMP_Read, Debug_ReleaseFree, tlog};

void destroy_background(void* bitmap, void*) {
    DestroyBitmap(static_cast<Bitmap*>(bitmap), nullptr);
}

void destroy_bitmap_list(void* list, void*) {
    DestroyBitmapList(static_cast<BitmapList*>(list), nullptr);
}

const DesktopDestructionServices& destruction() {
    static const DesktopDestructionServices services{tree_table(), destroy_background, destroy_bitmap_list};
    return services;
}

std::uint32_t timer_ms() {
    return ::timeGetTime();
}

void pump_messages() {
    Tactics_ProcessWinMessages();
}

void fill_backbuffer(int x, int y, int width, int height, int colour) {
    Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, x, y, width, height, colour);
}

void draw_background(const void* object, const mm_instant_ui::Rect* clip) {
    const auto* bitmap = static_cast<const Bitmap*>(object);
    if (clip) DrawBitmapClipped(bitmap, nullptr, 0, 0, reinterpret_cast<const NativeRect*>(clip));
    else DrawBitmap(bitmap, nullptr, 0, 0);
}

void release_palette(void* palette) {
    // The pinned shutdown calls free in the same allocation domain as BMP_Read.
    dk_free(&palette);
}

[[noreturn]] void unavailable_monochrome() {
    std::fputs("TIDesktop: pinned monochrome VGA output is unavailable in the standalone host\n", stderr);
    std::abort();
}

void mono_character(int, int, int) { unavailable_monochrome(); }
void mono_string(int, int, const char*) { unavailable_monochrome(); }

const DesktopFrameServices frame{
    .timer_ms = timer_ms,
    .mouse_double_click = Mouse_SetDoubleClick,
    .mouse_show = Mouse_Show,
    .mouse_hide = Mouse_Hide,
    .mouse_drag_on = Mouse_DragOn,
    .mouse_drag_off = Mouse_DragOff,
    .pump_messages = pump_messages,
    .peek_key = Key_PeekBufferedKey,
    .get_key = Key_GetBufferedKey,
    .peek_mouse = Mouse_PeekBufferedEvent,
    .get_mouse = Mouse_GetBufferedEvent,
    .mouse_current = Mouse_Current,
    .key_state = Key_CustomKeyState,
    .mouse_position = Mouse_SetPosition,
    .update_cursor = Cursor_UpdateFrame,
    .present = Graph_PageUpdate,
    .set_palette = Graph_PaletteSet,
    .fill_backbuffer = fill_backbuffer,
    .draw_background = draw_background,
    .release_palette = release_palette,
    .debug_character = mono_character,
    .debug_format = nullptr, // Resolved from the legacy CRT only for monochrome diagnostics.
    .debug_string = mono_string,
};

Desktop* delete_interface(Desktop* desktop, void*, unsigned flags) {
    return DesktopDeleteInterface(desktop, flags, destruction());
}

Desktop* delete_tactics(Desktop* desktop, void*, unsigned flags) {
    return DesktopDeleteTactics(desktop, flags, destruction());
}

// Exact bare-return/default slots from the base class, not placeholders for
// TIDesktop overrides.
void interface_dump(Desktop*, void*, Layer*, int) {}
std::uint32_t interface_timer(Desktop*, void*) { return 0; }
void interface_void(Desktop*, void*) {}
void interface_load_tips(Desktop*, void*, Layer*) {}
void interface_change_tip(Desktop*, void*, const char*) {}
NativeRect* interface_tip(Desktop*, void*, NativeRect* result, const char*, const Mouse*) {
    *result = MakeNativeRect({});
    return result;
}

void load_settings(Desktop* desktop, void*) {
    DesktopLoadSettings(desktop, settings);
}

void save_settings(Desktop* desktop, void*) {
    DesktopSaveSettings(desktop, settings);
}

void close_layer(Desktop* desktop, void*, Layer* layer, int modal) {
    DesktopCloseLayer(desktop, layer, modal, {rect_table(), Debug_Assert});
}

template<auto Operation>
void frame_desktop(Desktop* desktop, void*) {
    Operation(desktop, frame);
}

template<auto Operation>
void frame_only(Desktop*, void*) {
    Operation(frame);
}

std::uint32_t tactics_timer(Desktop*, void*) {
    return DesktopTacticsTimer(frame);
}

void tactics_init(Desktop* desktop, void*, Layer* layer) {
    DesktopInitialize(desktop, layer, bitmap_io);
}

#ifdef DARKREIGN_PORTMASTER
void tactics_refresh(Desktop* desktop, void*, const mm_instant_ui::Rect*);
enum class PadWidget { none, button, dropdown, scrollbox, slider, text };

PadWidget Widget(const Layer& layer) {
    if (!layer.vtable) return PadWidget::none;
    const auto update = layer.vtable[5];
    if (update == slot(mm_instant_ui::button_update)) return PadWidget::button;
    if (update == slot(mm_instant_ui::dropdown_update)) return PadWidget::dropdown;
    if (update == slot(mm_instant_ui::scrollbox_update)) return PadWidget::scrollbox;
    if (update == slot(UpdateSlider)) return PadWidget::slider;
    if (update == slot(UpdateEdit) || update == slot(UpdateIOEdit)) return PadWidget::text;
    return PadWidget::none;
}

void CollectPadLayers(Layer* layer, std::vector<Layer*>& targets) {
    for (; layer; layer = layer->next) {
        if ((layer->flags & 0x2001U) != 0x2000U) continue;
        const auto type = Widget(*layer);
        if (type != PadWidget::none) {
            if (layer->rect.coordinates.width > 0 && layer->rect.coordinates.height > 0) targets.push_back(layer);
        } else {
            CollectPadLayers(layer->child, targets);
        }
    }
}

struct PadDesktop {
    Desktop* desktop{};
    Layer* modal{};
    Layer* focus{};
    Layer* edit{};
    int snapshot{};
};
PadDesktop pad_desktop;

std::vector<Layer*> PadTargets() {
    std::vector<Layer*> targets;
    if (pad_desktop.desktop) {
        CollectPadLayers(pad_desktop.modal ? pad_desktop.modal->child : pad_desktop.desktop->first, targets);
    }
    return targets;
}

void NotifySlider(Layer* layer) {
    RecalculateSlider(layer, nullptr);
    mm_instant_ui::object_event(reinterpret_cast<mm_instant_ui::Object*>(layer), nullptr, 0x0C,
                                reinterpret_cast<mm_instant_ui::Mouse*>(&pad_desktop.desktop->mouse));
}

bool EndPadEdit(bool commit) {
    auto* layer = pad_desktop.edit;
    if (!layer) return false;
    pad_desktop.edit = nullptr;
    const auto targets = PadTargets();
    if (std::find(targets.begin(), targets.end(), layer) == targets.end()) return false;
    if (Widget(*layer) == PadWidget::dropdown) {
        auto& control = *reinterpret_cast<DropDown*>(layer);
        DesktopPadRestoreDropDown(control, commit ? control.scrollbox.selected : pad_desktop.snapshot);
        if (commit && layer->event) {
            layer->event(reinterpret_cast<mm_instant_ui::Object*>(layer), 0x16,
                         reinterpret_cast<mm_instant_ui::Mouse*>(&pad_desktop.desktop->mouse));
        }
        tactics_refresh(pad_desktop.desktop, nullptr, nullptr);
    } else if (Widget(*layer) == PadWidget::slider && !commit) {
        DesktopPadRestoreSlider(*reinterpret_cast<Slider*>(layer), pad_desktop.snapshot);
        NotifySlider(layer);
    }
    return true;
}

void DesktopPadPointer() {
    EndPadEdit(false);
    if (std::exchange(pad_desktop.focus, nullptr) && pad_desktop.desktop)
        tactics_refresh(pad_desktop.desktop, nullptr, nullptr);
}

bool DesktopPadRepeat() { return pad_desktop.focus != nullptr; }

bool DesktopPadHasFocus() {
    if (pad_desktop.modal || pad_desktop.edit) return true;
    if (!pad_desktop.focus) return false;
    const auto targets = PadTargets();
    return std::find(targets.begin(), targets.end(), pad_desktop.focus) != targets.end();
}

bool DesktopPadFocusText() {
    auto* focus = pad_desktop.focus;
    if (!focus) return false;
    const auto targets = PadTargets();
    if (std::find(targets.begin(), targets.end(), focus) == targets.end() ||
        Widget(*focus) != PadWidget::text) return false;
    DesktopSetKeyFocus(pad_desktop.desktop, nullptr, focus, 1);
    return Input_TextFocused();
}

void DesktopPadAction(PadAction action) {
    if (!pad_desktop.desktop || action > PadAction::right) return;
    if (action == PadAction::back) {
        if (EndPadEdit(false)) return;
        Key_HandleScan(1, true);
        Key_HandleScan(1, false);
        return;
    }
    if (action == PadAction::activate && EndPadEdit(true)) return;
    const auto targets = PadTargets();
    if (targets.empty()) return;
    auto* focus = pad_desktop.focus;
    if (std::find(targets.begin(), targets.end(), focus) == targets.end()) {
        if (action == PadAction::activate) return;
        pad_desktop.edit = nullptr;
        pad_desktop.focus = *std::min_element(targets.begin(), targets.end(), [](auto* a, auto* b) {
            const auto& x = a->rect.coordinates;
            const auto& y = b->rect.coordinates;
            return std::pair{x.y, x.x} < std::pair{y.y, y.x};
        });
        tactics_refresh(pad_desktop.desktop, nullptr, nullptr);
        return;
    }
    const auto kind = Widget(*focus);
    if (action == PadAction::activate) {
        if (kind == PadWidget::dropdown) {
            auto& box = *reinterpret_cast<DropDown*>(focus);
            if (box.scrollbox.items.count < 1) return;
            pad_desktop.edit = focus;
            pad_desktop.snapshot = box.scrollbox.selected;
            box.state |= 1U;
            focus->rect.coordinates = box.open_rect.coordinates;
            ScrollBoxSetSelectedIndex(focus, nullptr, std::max(0, pad_desktop.snapshot));
            ScrollBoxRefresh(focus, nullptr);
        } else if (kind == PadWidget::slider) {
            auto& slider = *reinterpret_cast<Slider*>(focus);
            if (!slider.position) return;
            pad_desktop.edit = focus;
            pad_desktop.snapshot = *slider.position;
        } else if (kind == PadWidget::text) {
            DesktopPadFocusText();
        } else if (kind == PadWidget::button) {
            constexpr auto hover_flag = 0x400U;
            const auto hovered = focus->flags & hover_flag;
            auto mouse = pad_desktop.desktop->mouse;
            const auto& rect = focus->rect.coordinates;
            mouse.x = rect.x + rect.width / 2;
            mouse.y = rect.y + rect.height / 2;
            mm_instant_ui::Object* route{};
            auto* object = reinterpret_cast<mm_instant_ui::Object*>(focus);
            mm_instant_ui::button_update(object, nullptr, &route, 3, reinterpret_cast<mm_instant_ui::Mouse*>(&mouse));
            mm_instant_ui::button_update(object, nullptr, &route, 4, reinterpret_cast<mm_instant_ui::Mouse*>(&mouse));
            // A synthetic click sets mouse hover, but no mouse route owns that hover.
            const auto remaining = PadTargets();
            if (std::find(remaining.begin(), remaining.end(), focus) != remaining.end()) {
                if (!hovered) focus->flags &= ~hover_flag;
            } else if (pad_desktop.focus == focus) {
                pad_desktop.focus = nullptr;
            }
        } else if (kind == PadWidget::scrollbox && focus->event) {
            focus->event(reinterpret_cast<mm_instant_ui::Object*>(focus), 0x16,
                         reinterpret_cast<mm_instant_ui::Mouse*>(&pad_desktop.desktop->mouse));
        }
        return;
    }

    const int delta = action == PadAction::up || action == PadAction::left ? -1 : 1;
    if (pad_desktop.edit == focus && kind == PadWidget::slider) {
        if (action != PadAction::left && action != PadAction::right) return;
        auto& slider = *reinterpret_cast<Slider*>(focus);
        if (!slider.total || !slider.page) return;
        *slider.position = std::clamp(*slider.position + delta * (slider.step ? *slider.step : 1),
                                      0, std::max(0, *slider.total - *slider.page));
        NotifySlider(focus);
        return;
    }
    if ((kind == PadWidget::dropdown && pad_desktop.edit == focus) ||
        (kind == PadWidget::scrollbox && (action == PadAction::up || action == PadAction::down))) {
        auto& box = *reinterpret_cast<ScrollBox*>(focus);
        if (box.items.count > 0) {
            const auto index = std::clamp(box.selected + delta, 0, box.items.count - 1);
            if (kind == PadWidget::dropdown || index != box.selected) {
                ScrollBoxSetSelectedIndex(focus, nullptr, index);
                ScrollBoxSetIndexPosition(focus, nullptr, index);
                ScrollBoxRefresh(focus, nullptr);
                return;
            }
        }
    }
    const auto& rect = focus->rect.coordinates;
    const bool vertical = action == PadAction::up || action == PadAction::down;
    const auto metric = [&](const Layer* candidate) {
        const auto& r = candidate->rect.coordinates;
        const auto dx = r.x + r.width / 2 - rect.x - rect.width / 2;
        const auto dy = r.y + r.height / 2 - rect.y - rect.height / 2;
        const auto main = (vertical ? dy : dx) * delta;
        return std::tuple{main <= 0, main <= 0 ? main : main + 2 * std::abs(vertical ? dx : dy)};
    };
    auto* target = focus;
    for (auto* candidate : targets) {
        if (candidate == focus) continue;
        if (target == focus || metric(candidate) < metric(target)) target = candidate;
    }
    if (target != focus) {
        pad_desktop.focus = target;
        tactics_refresh(pad_desktop.desktop, nullptr, nullptr);
    }
}

int RunDesktopPad(Desktop* desktop, void* context, Layer* layer, int modal) {
    EndPadEdit(false);
    const auto previous = pad_desktop;
    const auto callbacks = Handheld_GetFocusCallbacks();
    pad_desktop = {desktop, layer};
    Handheld_SetFocusCallbacks({
        .action = DesktopPadAction,
        .repeat = DesktopPadRepeat,
        .pointer = DesktopPadPointer,
        .focus_highlighted_text = DesktopPadFocusText,
        .has_focus = DesktopPadHasFocus,
        .secondary_uses_back = true,
    });
    const int result = DesktopRunProcess(desktop, context, layer, modal);
    Input_SetTextFocus(false);
    pad_desktop = previous;
    Handheld_SetFocusCallbacks(callbacks);
    return result;
}
#endif

void tactics_draw(Desktop* desktop, void*, Layer* layer, const mm_instant_ui::Rect* clip) {
    DesktopTacticsDraw(desktop, layer, clip, frame);
}

void tactics_refresh(Desktop* desktop, void*, const mm_instant_ui::Rect* clip) {
    DesktopTacticsRefresh(desktop, clip, frame);
}

void tactics_update_pre(Desktop* desktop, void*) {
#ifdef DARKREIGN_PORTMASTER
    const auto* keyboard = desktop->keyboard_leaf;
    Input_SetTextFocus(keyboard && Widget(*keyboard) == PadWidget::text);
#endif
    DesktopTacticsUpdatePre(frame);
    if (Tactics_WindowCloseRequested()) {
        desktop->flags &= ~3U; // Stop both the outer and modal runs.
        ::dk::g_video_state = 6;
    }
}

void tactics_update_post(Desktop* desktop, void*) {
#ifdef DARKREIGN_PORTMASTER
    const auto targets = PadTargets();
    if (auto* focus = pad_desktop.focus; focus && std::find(targets.begin(), targets.end(), focus) != targets.end()) {
        const auto& r = focus->rect.coordinates;
        // Use the stock focused-button frame color in this desktop's palette.
        Graph_BmpHollowBox(Backbuf_GetBackbuffer(), nullptr, nullptr, r.x, r.y, r.width, r.height,
                           ::dk::interface_frame_palette[6]);
    }
#endif
    if (::dk::g_mono_screen_active) {
        auto diagnostics = frame;
        diagnostics.debug_format = &std::sprintf;
        DesktopTacticsUpdatePost(desktop, diagnostics);
        return;
    }
    DesktopTacticsUpdatePost(desktop, frame);
}

void set_dump_context(int line) {
    ::dk::g_trace_file = "D:\\Dev\\Projects\\DarkReign\\IfTactics\\TiDesktop.cpp";
    ::dk::g_trace_line = line;
}

void tactics_dump(Desktop* desktop, void*, Layer* layer, int depth) {
    if (!layer) {
        layer = desktop->first;
        set_dump_context(0x10B);
        tlog(4, "Desktop Tree:");
    }
    const auto indent = add(add(depth, depth), depth);
    const auto remaining = subtract(30, indent);
    for (; layer; layer = layer->next) {
        set_dump_context(0x112);
        const int branch = layer->next ? -61 : -64; // signed CP437 0xC3 / 0xC0
        tlog(4, "%*s%c\xC4 %-*s %c\n", indent, "", branch,
             remaining, layer->name.data, layer->flags & 0x2000U ? 'V' : ' ');
        if (auto* child = layer->child) {
            const auto* table = desktop->table;
            const auto dump = reinterpret_cast<decltype(&tactics_dump)>(table[1]);
            dump(desktop, nullptr, child, add(depth, 1));
        }
    }
}

// 005A8DC0: hidden IRect destination in ECX, x in EDX, y/tip/font on stack.
void* draw_tip(void* result, int x, int y, const char* tip, void* font_storage) {
    const auto& font = *static_cast<const InterfaceFont*>(font_storage);
    const auto height = ::dk::g_latin_fonts
        ? ::dk::font_slot_height(font.index)
        : ::dk::japanese_font_height_word();
    const auto width = add(Font_Width(tip, font.index), 2);
    const auto* colors = ::dk::interface_frame_palette;
    Graph_BmpHollowBox(Backbuf_GetBackbuffer(), nullptr, nullptr, x, y,
                       add(width, 1), add(height, 1), colors[5]);
    const auto inner_x = add(x, 1);
    const auto inner_y = add(y, 1);
    fill_backbuffer(inner_x, inner_y, subtract(width, 1), subtract(height, 1), colors[8]);
    const auto remap = reinterpret_cast<std::uintptr_t>(font.remap) + font.remap_offset;
    Font_XPrint(inner_x, inner_y, tip, 0, font.index, reinterpret_cast<const std::uint8_t*>(remap),
                nullptr, Backbuf_GetBackbuffer());
    *static_cast<NativeRect*>(result) = MakeNativeRect({x, y, width, height});
    return result;
}

NativeRect* tactics_tip(Desktop* desktop, void*, NativeRect* result, const char* tip,
                                   const Mouse* mouse) {
    return static_cast<NativeRect*>(DesktopDrawTooltip(desktop, result, tip, mouse, draw_tip));
}

// 005B3A78: 36 IDesktop slots. The derived table copies inherited slots and
// replaces only the entries which differ in 005B37B8.
const auto& interface_table() {
    static const std::array table{
        slot(delete_interface), slot(interface_dump), slot(DesktopDragOnInterface), slot(DesktopDragOffInterface),
        slot(interface_timer), slot(DesktopNewObject), slot(DesktopDrawInterface), slot(DesktopInitInterface),
        slot(DesktopInitChildren), slot(DesktopShutdownInterface), slot(load_settings), slot(save_settings),
        slot(DesktopUpdateInterface), slot(DesktopRunPreInterface), slot(DesktopRunInterface), slot(DesktopRunProcess),
        slot(interface_void), slot(close_layer), slot(DesktopOpenLayer), slot(interface_void),
        slot(interface_void), slot(interface_void), slot(interface_void), slot(DesktopFindLayer),
        slot(interface_tip), slot(DesktopSetKeyFocus), slot(DesktopKeyFocus), slot(DesktopSetVisibleSlot),
        slot(DesktopSetInvisibleSlot), slot(DesktopClearFocus), slot(DesktopRefreshInterface), slot(DesktopRemoveRoutes),
        slot(DesktopRemoveLayer), slot(interface_load_tips), slot(interface_change_tip), slot(interface_void),
    };
    static_assert(table.size() == 0x90 / 4);
    return table;
}

const std::uintptr_t* tactics_table() {
    static const auto table = [] {
        std::array<std::uintptr_t, 0x9C / 4> slots{};
        const auto& base = interface_table();
        for (std::size_t index = 0; index < base.size(); ++index) slots[index] = base[index];
        const auto set = [&](unsigned offset, auto function) { slots[offset / 4] = slot(function); };
        set(0x00, delete_tactics);
        set(0x04, tactics_dump);
        set(0x08, frame_desktop<DesktopTacticsDragOn>);
        set(0x0C, frame_desktop<DesktopTacticsDragOff>);
        set(0x10, tactics_timer);
        set(0x14, DesktopTacticsNewObject);
        set(0x18, tactics_draw);
        set(0x1C, tactics_init);
        set(0x24, frame_desktop<DesktopTacticsShutdown>);
        set(0x34, frame_desktop<DesktopTacticsRunPre>);
#ifdef DARKREIGN_PORTMASTER
        set(0x3C, RunDesktopPad);
#endif
        set(0x40, frame_only<DesktopTacticsRunPost>);
        set(0x4C, tactics_update_pre);
        set(0x50, frame_desktop<DesktopTacticsUpdateKeyboard>);
        set(0x54, frame_desktop<DesktopTacticsUpdateMouse>);
        set(0x58, tactics_update_post);
        set(0x60, tactics_tip);
        set(0x78, tactics_refresh);
        set(0x84, DesktopLoadTooltips);
        set(0x88, DesktopChangeTooltip);
        set(0x8C, frame_desktop<DesktopTacticsDrawPre>);
        set(0x90, DesktopSetTacticsKeyHandler);
        set(0x94, DesktopGetTacticsKeyHandler);
        set(0x98, delete_tree);
        return slots;
    }();
    return table.data();
}

} // namespace

#ifdef DARKREIGN_PORTMASTER
const Layer* DesktopPadFocusedLayer() noexcept {
    return pad_desktop.focus;
}

void DesktopPadRestoreSlider(Slider& slider, int snapshot) {
    if (slider.position) *slider.position = snapshot;
}

void DesktopPadRestoreDropDown(DropDown& dropdown, int snapshot) {
    auto* layer = reinterpret_cast<Layer*>(&dropdown);
    DropDownSetSelectedIndex(layer, nullptr, snapshot);
    dropdown.state &= ~1U;
    layer->rect.coordinates = dropdown.closed_rect.coordinates;
    dropdown.scrollbox.hovered = -1;
}
#endif

const DesktopConstructionServices& LiveDesktopConstructionServices() {
    static const DesktopConstructionServices services{
        tree_table(), interface_table().data(), tactics_table(), point_table(), mouse_table(),
        rect_table(), BitmapVtable(), MLString_KeyLookupPtrDef,
    };
    return services;
}

Desktop* ConstructDesktop(void* storage, const char* name, const char* background, const char* asset_directory) {
    return ConstructDesktop(storage, name, background, asset_directory, LiveDesktopConstructionServices());
}

Desktop* ConstructTacticsDesktopEntry(Desktop* desktop, void*, const char* name, MenuPoll poll,
                                                  const Bitmap* bitmap, const char* asset_directory) {
    return ConstructTacticsDesktop(desktop, name, poll, bitmap, asset_directory,
                                   LiveDesktopConstructionServices());
}

Desktop* ConstructInterfaceDesktopEntry(Desktop* desktop, void*, const char* name, MenuPoll poll) {
    return ConstructInterfaceDesktop(desktop, name, poll, LiveDesktopConstructionServices());
}

void DestroyInterfaceDesktopEntry(Desktop* desktop, void*) {
    DesktopDeleteInterface(desktop, 0, destruction());
}

void DestroyDesktopTree(Desktop* desktop, void*) {
    desktop->table = tree_table();
    while (auto* layer = desktop->first) {
        if (!DesktopFreeTreeNode(desktop, nullptr, layer)) break;
    }
}

int LoadBitmapPalette(std::uint8_t** palette, const char* filename, const char* directory) {
    return LoadBitmapPaletteWith(palette, filename, directory, bitmap_io);
}

void* DrawDesktopTip(void* result, int x, int y, const char* tip, void* font) {
    return draw_tip(result, x, y, tip, font);
}

} // namespace dk::mm_instant
