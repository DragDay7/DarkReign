auto& operation = current_operation();
auto& dragging = at<std::uint8_t>(0x00743CF4U);
if (event == 0) {
    zone_update(0x24);
    draw_misc(0x24);
} else if (event == 1) {
    if (operation == 3) {
        const auto& zone = igi_zones()[0x24];
        const int cx = zone.left + (zone.right - zone.left + 1) / 2;
        const int cy = zone.top + (zone.bottom - zone.top + 1) / 2;
        const int mx = at<int>(0x00746FACU);
        const int my = at<int>(0x00746FB0U);
        if (dragging) {
            auto& min_x = at<int>(0x00747134U);
            auto& min_y = at<int>(0x00747138U);
            min_x = wrapped_difference(min_x, wrapped_difference(cx, mx));
            min_y = wrapped_difference(min_y, wrapped_difference(cy, my));
            Mouse_SetPosition(cx, cy);
        } else if (mouse_moved_from_origin(2)) {
            at<std::uint16_t>(0x00743CF0U) = static_cast<std::uint16_t>(mx);
            at<std::uint16_t>(0x00743CF2U) = static_cast<std::uint16_t>(my);
            Mouse_Hide();
            Mouse_SetPosition(cx, cy);
            dragging = 1;
        }
    } else if (operation == 4) {
        if (dragging) {
            const int x = (static_cast<std::uint16_t>(IGI_GetMinimapTileX(at<int>(0x00746FACU))) - 9) * 24;
            const int y = (static_cast<std::uint16_t>(IGI_GetMMX(at<int>(0x00746FB0U))) - 9) * 24;
            if (x != at<int>(0x005D3DF0U) || y != at<int>(0x005D3DF4U)) Map_ScrollTo(x, y);
            constrain_minimap_frame();
        } else if (mouse_moved_from_origin(3)) dragging = 1;
    }
} else if (event == 2) {
    switch (mouse_event_flags()) {
    case 0x20:
        if (idle()) start_scroll_drag(0x24, operation, 3);
        break;
    case 0x40:
        if (idle()) {
            start_scroll_drag(0x24, operation, 4);
            if ((click_modifiers() & 3) || (!first_selected_unit() && !action_mode())) dragging = 1;
        }
        break;
    case 0x200:
        if (operation != 4) break;
        Mouse_SetBounds(0, 0, 639, 479);
        operation = 0;
        if (dragging) break;
        switch (action_mode()) {
        case 0: case 1: case 2:
            if (auto* unit = first_selected_unit()) {
                play_unit_sound<0x14C>(unit);
                Orders_QueueMove(view_team(), &selected_units(), click_x(), click_y(), action_mode() == 3);
            }
            set_action(0);
            break;
        case 3: case 4:
            if (auto* unit = first_selected_unit()) {
                play_unit_sound<0x14C>(unit);
                const int fire = click_fire_mode();
                if (auto* target = click_unit()) Orders_QueueFireAtUnit(view_team(), &selected_units(), target->id, fire);
                else if (auto* building = click_building())
                    Orders_QueueFireAtBuilding(view_team(), &selected_units(), building->id, fire);
                else Orders_QueueFireAtGround(view_team(), &selected_units(), click_x(), click_y(), fire);
            }
            set_action(0);
            break;
        case 6: IGI_AddNewMoveWaypoint(click_x(), click_y()); break;
        case 7: IGI_AddNewFireWaypoint(click_x(), click_y()); break;
        }
        break;
    case 0x400:
        if (operation == 3) {
            Mouse_SetBounds(0, 0, 639, 479);
            operation = 0;
            if (!scroll_drag_moved()) IGI_RightClickDeselect();
        }
        break;
    }
}
