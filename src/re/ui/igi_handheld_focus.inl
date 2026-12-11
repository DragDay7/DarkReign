struct HudFocusKey {
    int owner{}, zone{}, list{};
    portmaster::LegacyWord item{};
    bool operator==(const HudFocusKey&) const = default;
};

struct HudFocusTarget {
    HudFocusKey key;
    int left{}, top{}, right{}, bottom{};
    int row{-1}, column{-1};
    SList* list{};

    int x() const { return (left + right - 1) / 2; }
    int y() const { return (top + bottom - 1) / 2; }
    bool visible() const { return left < right && top < bottom; }
};

std::optional<HudFocusTarget> hud_focus;
bool hud_focus_visible;

int focus_modal() {
    constexpr int popups[]{0x11, 0xE, 0x16, 0x14, 0xC, 4, 3, 2};
    for (const int zone : popups)
        if (IGI_ZoneEnabled(zone) && igi_zones()[zone].handler) return zone;
    return 0;
}

bool focus_hit(const HudFocusTarget& target) {
    return target.visible() && IGI_GetActiveZoneAt(target.x(), target.y()) == target.key.zone &&
        IGI_HandheldZoneVisibleAt(target.key.zone, target.x(), target.y());
}

void focus_list(std::vector<HudFocusTarget>& targets, int owner, int zone, LegacyWord address) {
    auto* list = scroll_list(address);
    if (!list || !list->items || list->columns < 1 || list->row_height < 1) return;
    const int width = list->columns == 1 ? list->right - list->left + 1
        : list->column_width ? list->column_width : list->measured_width;
    if (width < 1) return;
    const auto& bounds = igi_zones()[zone];
    int index = 0;
    for (auto* node = list->items->head.get(); node; node = node->next, ++index) {
        const auto* entry = engine().memory().get(portmaster::LegacyRef<SListEntry>{node->data_word});
        const auto identity = entry->data ? portmaster::load_word(&entry->data) : portmaster::load_word(&entry->name);
        const int row = index / list->columns, column = index % list->columns;
        const int x = list->left + column * width - list->scroll_x;
        const int y = list->top + row * list->row_height - list->scroll_y;
        HudFocusTarget target{{owner, zone, static_cast<int>(address), identity},
            std::max<int>({x, list->left, bounds.left}), std::max<int>({y, list->top, bounds.top}),
            std::min<int>({x + width, list->right + 1, bounds.right + 1}),
            std::min<int>({y + list->row_height, list->bottom + 1, bounds.bottom + 1}), row, column, list};
        if (!target.visible() || focus_hit(target)) targets.push_back(target);
    }
}

auto focus_targets() {
    std::vector<HudFocusTarget> targets;
    const int panel = at<int>(0x00743CE0U);
    const int modal = focus_modal();
    const int owner = modal ? -modal : panel;
    const auto add = [&](int zone) {
        const auto& z = igi_zones()[zone];
        if (!IGI_ZoneEnabled(zone)) return;
        if (z.kind == 0 && !portmaster::load_word(z.unknown_0x24 + offsetof(IGI_InitialButtonData, enabled_image)))
            return;
        HudFocusTarget target{{owner, zone}, z.left, z.top, z.right + 1, z.bottom + 1};
        if (focus_hit(target)) targets.push_back(target);
    };
    const auto list = [&](int zone, LegacyWord address) {
        if (IGI_ZoneEnabled(zone)) focus_list(targets, owner, zone, address);
    };
    switch (modal) {
    case 0x11: add(0xF); add(0x10); return targets;
    case 0xE: add(0xD); return targets;
    case 0x16: add(0x15); return targets;
    case 0x14: add(0x13); return targets;
    case 0xC:
        list(9, 0x00747608U);
        for (const int zone : {5, 6, 7, 0xA, 0xB}) add(zone);
        return targets;
    case 3: case 4: case 2: add(modal); return targets;
    }
    for (const int zone : {0x17, 0x18, 0x19, 0x1E, 0x1F, 0x20, 0x22, 0x23}) add(zone);
    if ((at<std::uint8_t>(0x00747914U) & 1) || multiplayer()) add(0x21);
    if (first_selected_unit()) for (int zone = 0x1B; zone <= 0x1D; ++zone) add(zone);
    if (panel == 1) {
        const auto build = static_cast<unsigned>(at<int>(0x00747144U));
        if (build < 4) list(0x2C, 0x0074714CU + build * 4U);
        for (int zone = 0x28; zone <= 0x2B; ++zone) add(zone);
    } else if (panel == 2) {
        for (int zone = 0x2F; zone <= 0x38; ++zone) add(zone);
    } else if (panel == 3) {
        for (const int zone : {0x3B, 0x3C, 0x3D, 0x3E, 0x40, 0x43}) add(zone);
        list(0x42, 0x0074716CU);
    } else if (panel == 4) {
        for (int zone = 0x47; zone <= 0x4E; ++zone) if (zone != 0x49) add(zone);
        list(0x44, 0x007474FCU);
    } else if (panel == 5) {
        for (int zone = 0x4F; zone <= 0x58; ++zone) add(zone);
    } else if (panel == 6) {
        for (int zone = 0x59; zone <= 0x61; ++zone) add(zone);
    }
    return targets;
}

bool repair_hud_focus(const std::vector<HudFocusTarget>& targets) {
    const auto found = hud_focus ? std::ranges::find(targets, hud_focus->key, &HudFocusTarget::key) : targets.end();
    if (found != targets.end() && found->visible()) {
        hud_focus = *found;
        return true;
    }
    const HudFocusTarget* next = nullptr;
    const auto rank = [&](const HudFocusTarget& target) {
        const int distance = hud_focus ? std::abs(target.x() - hud_focus->x()) +
                                        std::abs(target.y() - hud_focus->y()) : 0;
        return std::tuple{distance, target.top, target.left};
    };
    for (const auto& target : targets)
        if (target.visible() && (!next || rank(target) < rank(*next))) next = &target;
    if (next) hud_focus = *next;
    else hud_focus.reset();
    return false;
}

void activate_hud_target(const HudFocusTarget& target) {
    if (!idle() || at<int>(0x00743CF8U) || !focus_hit(target)) return;
    PortInputEvent event{.flags = 0x40U, .x = target.x(), .y = target.y()};
    process_one_event(event);
    // The press can open/rebuild a modal, change a list or capture a different
    // zone. Never release onto that new owner or forward to the world map.
    const auto updated = focus_targets();
    const auto same = std::ranges::find(updated, target.key, &HudFocusTarget::key);
    if (same == updated.end() || !focus_hit(*same) || same->x() != event.x || same->y() != event.y) return;
    const int capture = at<int>(0x00743CF8U);
    if (capture && capture != target.key.zone) return;
    event.flags = 0x200;
    process_one_event(event);
}

bool handle_hud_focus(IGI_HandheldFocusAction action) {
    using Action = IGI_HandheldFocusAction;
    unsigned buttons{};
    Mouse_Current(nullptr, nullptr, &buttons);
    if (buttons & 3U) return false;
    if (IGI_HandheldSliderEditing()) {
        if (focus_modal()) {
            IGI_EndHandheldSlider(false);
            return true;
        }
        if (action == Action::back || action == Action::activate) IGI_EndHandheldSlider(action == Action::activate);
        else if (action == Action::left || action == Action::right)
            IGI_StepHandheldSlider(action == Action::right ? 1 : -1);
        return true;
    }
    if (!idle() || at<int>(0x00743CF8U)) return false;
    hud_focus_visible = true;
    const auto targets = focus_targets();
    const bool same_focus = repair_hud_focus(targets);
    if (action == Action::back) {
        const int modal = focus_modal();
        const int zone = modal == 0x11 ? 0x10 : modal == 0xE ? 0xD :
                         modal == 0x16 ? 0x15 : modal == 0x14 ? 0x13 : modal == 2 ? 2 : 0;
        if (zone) {
            const auto back = std::ranges::find_if(targets, [zone](const auto& t) { return t.key.zone == zone; });
            if (back != targets.end()) activate_hud_target(*back);
        } else if (modal == 0xC) toggle_popup(0xC, false);
        else if (!modal && action_mode()) set_action(0);
        else if (!modal && (at<int>(0x00743CE0U) == 5 || change_mfd_mode(5))) {
            for (const auto& target : focus_targets())
                if (target.key.zone == 0x58) { activate_hud_target(target); break; }
        }
        return true;
    }
    if (!hud_focus) return false;
    const auto current = *hud_focus;
    if (action == Action::activate) {
        if (same_focus && !(current.key.zone >= 0x50 && current.key.zone <= 0x53 &&
                            IGI_BeginHandheldSlider(current.key.zone)))
            activate_hud_target(current);
        return true;
    }
    const int dx = action == Action::left ? -1 : action == Action::right ? 1 : 0;
    const int dy = action == Action::up ? -1 : action == Action::down ? 1 : 0;
    const auto toolbar = [](int zone) { return zone >= 0x17 && zone <= 0x1D; };
    const HudFocusTarget* best = nullptr;
    std::tuple<int, int, int, int> rank{};
    for (const auto& target : targets) {
        if (target.key == current.key) continue;
        const bool neighbor = current.list && current.list == target.list &&
            current.row + dy == target.row && current.column + dx == target.column;
        const int x = target.x() - current.x(), y = target.y() - current.y();
        const int ahead = x * dx + y * dy, cross = std::abs(x * dy + y * dx);
        if (!neighbor && (!target.visible() || ahead <= 0)) continue;
        // Link the toolbar and the panel at their horizontal edges. Stay
        // within the current strip while it has a neighbor in that direction.
        const bool bridge = current.key.owner > 0 && dx && toolbar(current.key.zone) != toolbar(target.key.zone);
        const auto candidate = std::tuple{neighbor ? 0 : bridge ? 2 : 1, ahead + 2 * cross, cross, ahead};
        if (!best || candidate < rank) { best = &target; rank = candidate; }
    }
    if (best) {
        if (best->list && !best->visible()) {
            auto* list = best->list;
            const int row_top = best->row * list->row_height;
            const int view_height = list->bottom - list->top + 1;
            const int position = std::clamp(list->scroll_y, row_top + list->row_height - view_height, row_top);
            scroll_by(list, 0, position - list->scroll_y);
            zone_update(best->key.zone);
            const auto updated = focus_targets();
            const auto found = std::ranges::find(updated, best->key, &HudFocusTarget::key);
            if (found != updated.end() && found->visible()) hud_focus = *found;
        } else hud_focus = *best;
    }
    return true;
}
