if (event == 0) IGI_UpdateGameView();
else if (event == 1) game_view_drag();
else if (event == 2) {
    auto& operation = current_operation();
    auto& dragging = at<std::uint8_t>(0x00743CF4U);
    switch (mouse_event_flags()) {
    case 0x20:
        if (idle()) start_scroll_drag(0x25, operation, 2);
        break;
    case 0x40:
        if (idle()) game_view_start_left_drag();
        break;
    case 0x200:
        if (operation == 1) {
            Mouse_SetBounds(0, 0, 639, 479);
            if (dragging) {
                const auto left = at<std::uint16_t>(0x0074706AU);
                const auto top = at<std::uint16_t>(0x0074706CU);
                const auto right = static_cast<std::uint16_t>(IGI_ScreenToMapHorizontal(at<int>(0x00746FACU)));
                const auto bottom = static_cast<std::uint16_t>(IGI_ScreenToMapX(at<int>(0x00746FB0U)));
                UNIT* unit = first_selected_unit();
                IGI_GroupSelectUnitsInPixelRect(left, top, right, bottom,
                                                (click_modifiers() & 8) && unit ? static_cast<UNIT_TYPE*>(unit->type) : nullptr);
                Mouse_Show();
            } else IGI_ProcessMainViewLeftClick();
            operation = 0;
        } else if (pending_operation() == 5) {
            Mouse_SetBounds(0, 0, 639, 479);
            if (dragging) Mouse_Show();
            pending_operation() = 0;
        }
        break;
    case 0x400:
        if (operation == 2) {
            Mouse_SetBounds(0, 0, 639, 479);
            operation = 0;
            if (!scroll_drag_moved()) IGI_RightClickDeselect();
        }
        break;
    case 0x2000:
        if (!click_unit()) {
            if (auto* building = click_building(); building && building->team == view_team() &&
                (event_build_flags(building) & 0x40) && event_build_category(building, 0x0071794EU))
                IGI_SetPrimaryFacility(building);
        } else if (Units_ListSize(&selected_units()) == 1 && first_selected_unit()) {
            if (auto* type = carried_building(first_selected_unit())) {
                set_action(9);
                at<std::uint16_t>(0x00747148U) = static_cast<std::uint16_t>(type->index);
            } else if (at<std::uint8_t>(0x00743DA4U)) set_action(10);
            else if (at<std::uint8_t>(0x00743DAAU)) Orders_QueueUnPhase(view_team(), &selected_units());
            else Orders_QueueUnitSpecFunc(view_team(), &selected_units());
        }
        break;
    }
}
