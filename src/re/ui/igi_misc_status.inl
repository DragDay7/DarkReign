void __fastcall IGI_ZHandlerAPTRAI(int event) {
    DK_HIT(IGI_ZHandlerAPTRAI);
    if (event == 0) IGI_DispMfdBtn(0x20);
    else if (event == 1) {
        if (at<int>(0x00743CE0U) != 3 || action_mode() != 6 ||
            at<std::uint8_t>(0x00747294U) != 1 || Key_Pressed(0xF) || !first_selected_unit()) return;
        IGI_SetSelectedGlobalTrail(-1);
        if (IGI_IsZoneActive(0x3E)) {
            mouse_event_flags() = 0x200;
            IGI_DoZoneOperation(0x3E, 2);
        }
        change_mfd(at<int>(0x00747298U));
    } else if (left_down(event)) {
        std_message(0x0071844CU);
        change_mfd(3);
    }
}

void __fastcall IGI_ZHandlerAPTEAM(int event) {
    DK_HIT(IGI_ZHandlerAPTEAM);
    auto& shown = at<std::uint8_t>(0x00743D90U);
    const auto status = [](int other, int team) {
        return at<int>(0x00761208U + 0x274U * team + 4U * other);
    };
    if (event == 0) {
        zone_update(0x26);
        draw_misc(0x26);
    } else if (event == 1) {
        const int team = view_team();
        if (shown != team && !status(shown, team) && !Team_AgreedRelation(shown, team, 4))
            shown = static_cast<std::uint8_t>(view_team());
    } else if (left_down(event) && !at<std::uint8_t>(0x0074F175U)) {
        const auto& zone = igi_zones()[0x26];
        const int row = wrapped_difference(at<int>(0x00746FBCU), zone.top) / 17;
        const int col = wrapped_difference(at<int>(0x00746FB8U), zone.left) / 13;
        const int other = row * 4 + col;
        const int team = view_team();
        if (other == team || status(other, team) || Team_AgreedRelation(other, team, 4))
            shown = static_cast<std::uint8_t>(other);
    }
}

void __fastcall IGI_ZHandlerAPBARS(int event) {
    DK_HIT(IGI_ZHandlerAPBARS);
    if (event == 0) {
        zone_update(0x27);
        draw_misc(0x27);
    } else if (left_down(event)) IGI_DoForcedWaterSale();
}
