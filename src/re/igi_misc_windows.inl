void __fastcall IGI_ZHandlerAPTXTW(int event) {
    DK_HIT(IGI_ZHandlerAPTXTW);
    auto& length = at<int>(0x005F84C4U);
    auto* buffer = &at<char>(0x0070E3F0U);
    if (event == 0) {
        zone_update(3);
        draw_misc(3);
        return;
    }
    if (event == 1) {
        if (current_operation() == 5) track_text_scroll_drag(text_scroll_list());
        return;
    }
    if (event == 3) {
        length = 0;
        return;
    }
    if (event != 2) return;
    switch (mouse_event_flags()) {
    case 0x20:
        if (idle()) start_scroll_drag(3, current_operation(), 5);
        break;
    case 0x80:
        switch (at<int>(0x00746FC8U)) {
        case 0x1: TxtWnd_CloseWindow(0); break;
        case 0x1C:
            if (length > 0) {
                std::uintptr_t address{};
                switch (CRC32_buff(buffer, length)) {
                case 0x0ECA450EU: address = 0x005F9A28U; break;
                case 0x25C1BD9CU: case 0x5BEF7213U: case 0x79B68915U:
                case 0xE02AE50CU: case 0xFD3BFB68U: address = 0x005F9B88U; break;
                case 0x330A4A84U: address = 0x005F9A08U; break;
                case 0x426DB3B5U: address = 0x005F9B28U; break;
                case 0x5484085CU: address = 0x005F9A58U; break;
                case 0x7B970C60U: address = 0x005F9BC4U; break;
                case 0x93AC1D96U: address = 0x005F9BA0U; break;
                case 0xCA8E42E6U: address = 0x005F9B00U; break;
                case 0xCE7166C5U: address = 0x005F9ABCU; break;
                case 0xD54FD0DDU: address = 0x005F9BF8U; break;
                case 0xD7F73AF1U: address = 0x005F9A88U; break;
                case 0xDB7121CDU: address = 0x005F9A5CU; break;
                }
                if (address) add_text_window_message(address);
                length = 0;
            }
            TxtWnd_CloseWindow(0);
            break;
        case 0xC7: SList_Scroll(text_scroll_list(), 0, -50000); break;
        case 0xC8: SList_Scroll(text_scroll_list(), 0, -Font_Height(0)); break;
        case 0xC9: SList_Scroll(text_scroll_list(), 0, -16 * Font_Height(0)); break;
        case 0xCF: SList_Scroll(text_scroll_list(), 0, 50000); break;
        case 0xD0: SList_Scroll(text_scroll_list(), 0, Font_Height(0)); break;
        case 0xD1: SList_Scroll(text_scroll_list(), 0, 16 * Font_Height(0)); break;
        default:
            if (const int index = length; index < 0x103) {
                buffer[index] = static_cast<char>(lower_text_key(at<std::uint8_t>(0x00746FC4U)));
                buffer[++length] = '\0';
            }
            break;
        }
        break;
    case 0x200: {
        const auto& zone = igi_zones()[3];
        const int x = at<int>(0x00746FACU), y = at<int>(0x00746FB0U);
        const bool close = x > zone.right - 20 && x < zone.right - 4 && y > zone.top + 4 && y < zone.top + 20;
        if (close || x < zone.left || x > zone.right || y < zone.top || y > zone.bottom)
            TxtWnd_CloseWindow(0);
        break;
    }
    case 0x400:
        if (current_operation() == 5) {
            Mouse_SetBounds(0, 0, 639, 479);
            current_operation() = 0;
            scroll_drag_moved();
        }
        break;
    }
}

void __fastcall IGI_ZHandlerAPJAPC(int event) {
    DK_HIT(IGI_ZHandlerAPJAPC);
    if (event == 0) {
        zone_update(4);
        draw_misc(4);
    } else if (event == 1) {
        if (current_operation() == 6) track_scroll_drag(4, chat_scroll_list(), true, true);
    } else if (event == 2) {
        switch (mouse_event_flags()) {
        case 0x20:
            if (idle()) start_scroll_drag(4, current_operation(), 6);
            break;
        case 0x200: scroll_select_at_event(chat_scroll_list(), 0); break;
        case 0x400:
            if (current_operation() == 6) {
                Mouse_SetBounds(0, 0, 639, 479);
                current_operation() = 0;
                scroll_drag_moved();
            }
            break;
        case 0x2000: IGI_CloseJapChat(1); break;
        }
    } else if (event == 3) SList_Scroll(chat_scroll_list(), 0, 0);
}
