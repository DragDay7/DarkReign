void __fastcall IGI_ZHandlerAPSELL(int event) {
    DK_HIT(IGI_ZHandlerAPSELL);
    action_button(event, 0x17, 0xB);
}
void __fastcall IGI_ZHandlerAPPOWE(int event) {
    DK_HIT(IGI_ZHandlerAPPOWE);
    action_button(event, 0x18, 0xC);
}
void __fastcall IGI_ZHandlerAPREPA(int event) {
    DK_HIT(IGI_ZHandlerAPREPA);
    action_button(event, 0x19, 0xD);
}
void __fastcall IGI_ZHandlerAPCRED(int event) {
    DK_HIT(IGI_ZHandlerAPCRED);
    if (event == 0) draw_misc(0x1A);
    else if (event == 1) {
        const auto resource = at<std::uint8_t>(0x00743D90U);
        auto& shown = at<int>(0x00747080U);
        IGI_ApproachResourceValue(team_credits(resource), &shown);
        if (misc_zone_value(0x1A) != shown) zone_update(0x1A);
    } else if (left_down(event)) IGI_DoForcedWaterSale();
}
void __fastcall IGI_ZHandlerAPFIRE(int event) {
    DK_HIT(IGI_ZHandlerAPFIRE);
    mode_button(event, 0x1B, 3);
}
void __fastcall IGI_ZHandlerAPNOMV(int event) {
    DK_HIT(IGI_ZHandlerAPNOMV);
    mode_button(event, 0x1C, 4);
}
void __fastcall IGI_ZHandlerAPSTOP(int event) {
    DK_HIT(IGI_ZHandlerAPSTOP);
    if (event == 0) draw_top_button(0x1D);
    else if (event == 1) set_button(0x1D, false);
    else if (left_down(event)) {
        set_action(0);
        set_button(0x1D, true);
        if (first_selected_unit()) queue_stop(view_team(), &selected_units());
    }
}
void __fastcall IGI_ZHandlerAPBUIL(int event) {
    DK_HIT(IGI_ZHandlerAPBUIL);
    panel_button(event, 0x1E, 1);
}
void __fastcall IGI_ZHandlerAPCOMM(int event) {
    DK_HIT(IGI_ZHandlerAPCOMM);
    panel_button(event, 0x21, 4);
}
void __fastcall IGI_ZHandlerAPMENU(int event) {
    DK_HIT(IGI_ZHandlerAPMENU);
    panel_button(event, 0x22, 5);
}
void __fastcall IGI_ZHandlerAPORDE(int event) {
    DK_HIT(IGI_ZHandlerAPORDE);
    panel_button(event, 0x1F, 2);
}
void __fastcall IGI_ZHandlerAPSPEC(int event) {
    DK_HIT(IGI_ZHandlerAPSPEC);
    panel_button(event, 0x23, 6);
}
