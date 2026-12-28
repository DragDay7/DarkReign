#pragma once

namespace dk::sdl_video { struct DisplaySettings; }

namespace dk::shell_settings {

#ifndef DARKREIGN_PORTMASTER
inline constexpr char resolution_resize_hint[] = "Hold Ctrl while resizing the window to zoom in whole steps.";
#endif

struct ZoomPreview {
    char value[32]{};
    char hint[96]{};
};
ZoomPreview zoom_preview(const sdl_video::DisplaySettings& display);

} // namespace dk::shell_settings
