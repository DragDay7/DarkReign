constexpr std::uint16_t flags = 0x1FE;
rectangular_zone(0xC, 3, 0x004B9810U, flags, 0x140, 0x40, 0x1BC, 0x157);
IGI_SetZoneEnabled(0xC, 0);
IGI_ZIText(8, handler(0x004BA120U), 0x14A, 0x4A, 0x6B, 0x12, 2, 2,
           &at<char>(0x00747500U), 0xFF, text(0x005FA13CU), 0xB, 1, flags);
rectangular_zone(9, 5, 0x004BA150U, flags, 0x14A, 0x62, 0x1B4, 0xE4);
rectangular_zone(0xA, 0, 0x004BA440U, flags, 0x168, 0xEA, 0x17D, 0xFF);
rectangular_zone(0xB, 0, 0x004BA490U, flags, 0x17E, 0xEA, 0x193, 0xFF);
zone_button(5, 0x004B9990U, 0x005FA144U, 1, 0x14A, 0x103, flags);
zone_button(6, 0x004B9CC0U, 0x005FA150U, 1, 0x14A, 0x11C, flags);
zone_button(7, 0x004BA050U, 0x005FA15CU, 1, 0x14A, 0x135, flags);
for (int zone = 5; zone <= 0xB; ++zone) IGI_SetLinkedZone(zone, 0xC);
zone_button(0x4F, 0x004BA4E0U, 0x005FA168U, 2, 0x1DF, 0xCD, 0x80);
zone_button(0x54, 0x004BA680U, 0x005FA174U, 2, 0x1DF, 0xE7, 0x80);
zone_button(0x55, 0x004BA6E0U, 0x005FA180U, 2, 0x1DF, 0x101, 0x80);
zone_button(0x56, 0x004BA810U, 0x005FA18CU, 2, 0x1DF, 0x101, 0x80);
zone_button(0x57, 0x004BA940U, 0x005FA198U, 2, 0x1DF, 0x11B, 0x80);
zone_button(0x58, 0x004BAA70U, 0x005FA1A4U, 2, 0x1DF, 0x135, 0x80);
special_availability(0x4F, static_cast<unsigned>(networked()) < 1);
IGI_SetZoneEnabled(0x55, static_cast<unsigned>(networked()) < 1);
IGI_SetZoneEnabled(0x56, networked());
const auto volume_slider = [&](int zone, std::uintptr_t event, std::uintptr_t callback,
                               std::uint16_t top, std::uint16_t bottom, std::uint16_t maximum,
                               std::uint16_t value, std::uint8_t notify) {
    IGI_ZoneCreate(zone, 2, 0x210, top, 0x276, bottom, 0x80, handler(event));
    auto& item = slider(zone);
    item.dragging = 0;
    item.live_update = 1;
    item.offset = 0;
    item.span = 0x67;
    item.callback = slider_callback(callback);
    item.maximum = maximum;
    item.value = 0;
    IGI_SliderSetUserValue(zone, value, notify);
};
volume_slider(0x50, 0x004BA5C0U, 0x004AEC20U, 0x69, 0x77, 0x7F, at<std::uint16_t>(0x0074F2A8U), 1);
IGI_SetZoneEnabled(0x50, digital_on());
volume_slider(0x51, 0x004BA5F0U, 0x004AEC30U, 0x81, 0x8F, 0x7F,
              static_cast<std::uint16_t>(cd_volume()), 0);
IGI_SetZoneEnabled(0x51, music_on());
volume_slider(0x52, 0x004BA620U, 0x004AEC40U, 0x97, 0xA5, 0x3C, at<std::uint16_t>(0x0074F28CU), 0);
IGI_ZISlider(0x53, handler(0x004BA650U), slider_callback(0x004AEC50U), 1,
             0x210, 0xB1, 0x67, 0xF, 0x32, at<std::uint16_t>(0x0074F2ACU), 1, 0x80);
