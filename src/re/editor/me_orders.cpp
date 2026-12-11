#include "editor/me_orders.h"

#include "core/dk_globals.h"
#include "editor/me_controls.h"
#include "editor/me_path.h"

namespace dk::me_orders {
namespace {

using namespace me_panel;

Orders& orders() {
    return EditorOrders();
}

void reset_selections(Orders& state) {
    state.order = -1;
    state.behaviour = {-1, -1, -1};
}

void refresh(Orders& state) {
    for (auto* bar : state.menus) dispatch(bar, 0x3C);
}

void apply(Orders& state) {
    dispatch(me_active_brush(), 0xBC, state.behaviour.tenacity, state.behaviour.autonomy,
        2 - state.behaviour.preservation_position, state.order);
}

void apply_preset(Orders& state, const Behaviour& preset) {
    me::SetMenuBarActive(state.menus[0], nullptr, nullptr);
    dispatch(state.menus[0], 0x3C);
    state.behaviour = preset;
    for (int i = 1; i < 4; ++i) dispatch(state.menus[i], 0x3C);
    apply(state);
}

} // namespace

Orders& EditorOrders() noexcept {
    static Orders state{};
    return state;
}

void OnNewScenario(void* self, void*) {
    auto& state = *static_cast<Orders*>(self);
    const auto& team = teams()[0];
    state.defaults = {team.tenacity, 2 - team.self_preservation, team.autonomy};
    OnDeselect(self, nullptr);
}

void OnSelect(void* self, void*) {
    auto& state = *static_cast<Orders*>(self);
    reset_selections(state);
    if (!state.masks.tenacity && !state.masks.preservation_position && !state.masks.autonomy) {
        state.order = decode_mask(state.order_mask);
    } else if (!state.order_mask) {
        state.behaviour.tenacity = decode_mask(state.masks.tenacity);
        const int preservation = decode_mask(state.masks.preservation_position);
        if (preservation >= 0) state.behaviour.preservation_position = 2 - preservation;
        state.behaviour.autonomy = decode_mask(state.masks.autonomy);
    }
    refresh(state);
}

void OnDeselect(void* self, void*) {
    auto& state = *static_cast<Orders*>(self);
    reset_selections(state);
    state.masks = {};
    refresh(state);
}

void RefreshButtons(void* self, void*) {
    refresh(*static_cast<Orders*>(self));
}

int OrderChanged(Object*, int event, Mouse*) {
    if (event != 0x0C) return 0;
    auto& state = orders();
    for (int i = 1; i < 4; ++i) me::SetMenuBarActive(state.menus[i], nullptr, nullptr);
    for (int i = 1; i < 4; ++i) dispatch(state.menus[i], 0x3C);
    apply(state);
    return 0;
}

int BehaviourChanged(Object*, int event, Mouse*) {
    if (event != 0x0C) return 0;
    auto& state = orders();
    me::SetMenuBarActive(state.menus[0], nullptr, nullptr);
    dispatch(state.menus[0], 0x3C);
    apply(state);
    return 0;
}

int Guard(Object*, int event, Mouse*) {
    if (event == 0x11) apply_preset(orders(), {0, 2, 2});
    return 0;
}

int Pursue(Object*, int event, Mouse*) {
    if (event == 0x11) apply_preset(orders(), {2, 2, 1});
    return 0;
}

int Default(Object*, int event, Mouse*) {
    if (event == 0x11) apply_preset(orders(), orders().defaults);
    return 0;
}

int SetDefault(Object*, int event, Mouse*) {
    if (event == 0x11) orders().defaults = orders().behaviour;
    return 0;
}

void InitLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto& state = EditorOrders();
    state = {};
    auto* layer = panel(editor, "OrdersLayer", "OrdersLayer2", 0);
    label(editor, layer, "Order", "Orders", {448, 34, 192, 10});
    auto* order_menu = menu(layer, "OrderMenu", OrderChanged, &state.order);
    state.menus[0] = order_menu;
    me::SetMenuBarToggle(order_menu, nullptr, 0);
    state.order_buttons[0] = menu_button(editor, order_menu, "OrderScout", "Scout", {488, 50, 120, 18}, 121);
    state.order_buttons[1] = menu_button(editor, order_menu, "OrderHarass", "Harass", {488, 68, 120, 18}, 121);
    state.order_buttons[2] = menu_button(editor, order_menu, "OrderSearch", "Search & Destroy", {488, 86, 120, 18}, 121);

    label(editor, layer, "OrderBehav", "Behaviour Settings", {448, 119, 192, 10});
    button(editor, layer, "OrderBehavGuard", "Guard", Guard, {488, 134, 120, 18}, 121);
    button(editor, layer, "OrderBehavPursue", "Pursue", Pursue, {488, 152, 120, 18}, 121);
    button(editor, layer, "OrderBehavDefault", "Default", Default, {488, 170, 120, 18}, 121);

    struct Row {
        const char* names[2];
        const char* labels[2];
        const char* menu_name;
        const char* buttons[3];
        int Behaviour::*position;
    };
    constexpr Row rows[]{
        {{"OrderPR1", "OrderPR2"}, {"Pursuit", "Range"}, "OrderTenacityMenu",
            {"OrderPRLow", "OrderPRMed", "OrderPRHigh"}, &Behaviour::tenacity},
        {{"OrderDT1", "OrderDT2"}, {"Damage", "Tolerance"}, "OrderSelfPresMenu",
            {"OrderDTLow", "OrderDTMed", "OrderDTHigh"}, &Behaviour::preservation_position},
        {{"OrderIND1", "OrderIND2"}, {"Independence", ""}, "AutonomyMenu",
            {"OrderINDLow", "OrderINDMed", "OrderINDHigh"}, &Behaviour::autonomy},
    };
    constexpr const char* captions[]{"Low", "Med", "High"};
    constexpr int non_roman_first_label_offsets[]{-2, 0, 5};
    const bool roman_font = ::dk::g_latin_fonts != 0;
    int menu_index = 1;
    for (const auto& row : rows) {
        const int y = 198 + (menu_index - 1) * 24;
        const int first_y = roman_font ? y : y + non_roman_first_label_offsets[menu_index - 1];
        const bool inset_tolerance = !roman_font && menu_index == 2;
        label(editor, layer, row.names[0], row.labels[0], {458, first_y, 75, 20}, 0);
        label(editor, layer, row.names[1], row.labels[1],
            {inset_tolerance ? 466 : 458, y + (inset_tolerance ? 12 : 10), 75, 20}, 0);
        auto* bar = menu(layer, row.menu_name, BehaviourChanged, &(state.behaviour.*row.position));
        me::SetMenuBarToggle(bar, nullptr, 0);
        state.menus[menu_index++] = bar;
        for (int i = 0; i < 3; ++i)
            menu_button(editor, bar, row.buttons[i], captions[i], {533 + i * 32, y, 32, 18}, 33);
    }
    button(editor, layer, "OrderSetDefault", "Use as default", SetDefault, {488, 276, 120, 18}, 121);
}

} // namespace dk::me_orders
