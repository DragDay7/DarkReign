void __fastcall IGI_ZHandlerKIBACK(int event) {
    DK_HIT(IGI_ZHandlerKIBACK);
    handle_deferred_popup(event, 0x14);
}
void __fastcall IGI_ZHandlerKIDOIT(int event) {
    DK_HIT(IGI_ZHandlerKIDOIT);
    zone_update(0x13);
    if (button_event(0x13, event, 0) == 1) {
        remove_network_player();
        toggle_popup(0x14, false);
    }
}
void __fastcall IGI_ZHandlerSIBACK(int event) {
    DK_HIT(IGI_ZHandlerSIBACK);
    handle_deferred_popup(event, 0x16);
}
void __fastcall IGI_ZHandlerSIDOIT(int event) {
    DK_HIT(IGI_ZHandlerSIDOIT);
    zone_update(0x15);
    if (button_event(0x15, event, 0) == 1) {
        resume_network_game();
        toggle_popup(0x16, false);
    }
}
void __fastcall IGI_ZHandlerKILIST(int event) {
    DK_HIT(IGI_ZHandlerKILIST);
    if (!event) {
        zone_update(0x12);
        draw_misc(0x12);
    }
}
void __fastcall IGI_ZHandlerOKBACK(int event) {
    DK_HIT(IGI_ZHandlerOKBACK);
    handle_deferred_popup(event, 14);
}
void __fastcall IGI_ZHandlerOKBUTT(int event) {
    DK_HIT(IGI_ZHandlerOKBUTT);
    zone_update(13);
    if (button_event(13, event, 0) == 1) {
        change_enabled(14, 0);
        if (const auto callback = okay_callback()) callback();
    }
}
void __fastcall IGI_ZHandlerCFBACK(int event) {
    DK_HIT(IGI_ZHandlerCFBACK);
    if (event == 3 || event == 4) {
        if (!multiplayer()) at<int>(0x0074E60CU) = event == 3 ? 4 : 3;
    } else handle_deferred_popup(event, 17);
}
void __fastcall IGI_ZHandlerCFBUTY(int event) {
    DK_HIT(IGI_ZHandlerCFBUTY);
    confirm_button(event, 15, 1);
}
void __fastcall IGI_ZHandlerCFBUTN(int event) {
    DK_HIT(IGI_ZHandlerCFBUTN);
    confirm_button(event, 16, 0);
}
