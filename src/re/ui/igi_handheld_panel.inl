bool IGI_CycleHandheldPanel(int direction) {
    if (!idle() || !direction || IGI_HandheldSliderEditing()) return false;
    // Display order, not numeric mode order.
    constexpr int modes[]{1, 4, 5, 2, 3, 6};
    constexpr int tabs[]{0x1E, 0x21, 0x22, 0x1F, 0x20, 0x23};
    const int current = at<int>(0x00743CE0U);
    const auto* begin = std::find(std::begin(modes), std::end(modes), current);
    if (begin == std::end(modes)) return false;
    const auto from = static_cast<int>(begin - modes);
    const int stride = direction > 0 ? 1 : -1;
    for (int step = 1; step < static_cast<int>(std::size(modes)); ++step) {
        const int slot = (from + stride * step + static_cast<int>(std::size(modes))) %
                         static_cast<int>(std::size(modes));
        if (!IGI_ZoneEnabled(tabs[slot])) continue;
        if (modes[slot] == 4 && !(at<std::uint8_t>(0x00747914U) & 1) && !multiplayer()) continue;
        if (change_mfd_mode(modes[slot])) return at<int>(0x00743CE0U) == modes[slot];
    }
    return false;
}
