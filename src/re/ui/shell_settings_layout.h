#pragma once

namespace dk::sdl_video { struct DisplaySettings; }

namespace dk::shell_settings {

struct ZoomPreview {
    char value[32]{};
    char hint[96]{};
};
ZoomPreview zoom_preview(const sdl_video::DisplaySettings& display);

} // namespace dk::shell_settings
