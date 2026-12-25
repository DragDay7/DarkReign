Tactics_InitGameSpecifics();
if (current_video_state() == 0) {
    Sound_StopAllVoices();
    Graph_ScreenClear();
    Tactics_CloseGameSpecifics();
    return;
}
#if defined(DARKREIGN_STANDALONE)
standalone_startup_stage("Tactics_MainGameLoop: scenario initialized");
standalone_startup_stage(string_at(0x0074E718U));
standalone_startup_stage(definition_root());
#endif
current_video_state() = 3;
const auto multiplayer = orig_fn<int (__fastcall*)()>(0x0058D400U);
while (current_video_state() == 3 || current_video_state() == 4) {
    frame_interval() = 1000 / speed();
    auto* const timing = game_timing();
    if (advance_game_clock(timing[0])) {
        ++timing[0];
        timing_fields()[1] = std::bit_cast<int>(Timer_get_ms() - static_cast<unsigned>(timing_fields()[0]));
        timing_fields()[0] = std::bit_cast<int>(Timer_get_ms());
        if (menu_flag_b() && multiplayer()) orig_fn<void (__fastcall*)()>(0x0058CAA0U)();
        if (current_video_state() != 4 && !menu_flag_b() &&
            (multiplayer() || !IGI_IsPopupWindowActive())) {
            Tactics_GamePlay();
        }
    } else {
        timing[3] = timing[2];
        const auto filtered = (240U * static_cast<unsigned>(timing[1]) + (static_cast<unsigned>(timing[0]) << 12)) >> 8;
        timing[1] = static_cast<int>(filtered);
        timing[2] = static_cast<int>((std::min)(filtered >> 8, 2U));
        if (timing[3] != timing[2]) {
            orig_fn<void (__fastcall*)(int)>(0x004AD380U)(timing[2]);
        }
        timing[0] = 0;
        Tactics_UpdateDisplay();
    }
    orig_fn<void (__fastcall*)()>(0x004BFDD0U)();
    if (!Tactics_ProcessWinMessages()) current_video_state() = 6;
}
orig_fn<void (__fastcall*)()>(0x00586E40U)();
Sound_StopAllVoices();
Graph_ScreenClear();
Tactics_CloseGameSpecifics();
