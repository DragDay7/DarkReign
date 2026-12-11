#pragma once

#include "core/dk_structs.h"

namespace dk {

struct GameplayLayout {
    int frame_w;
    int frame_h;
    int view_w;
    int view_h;
    int top_bar_dx;
    int right_dx;
    int bottom_dy;
    int popup_dx;
    int popup_dy;
    int build_extra_rows;
    int build_extra_h;
    int build_list_h;
    int build_bar_y;
};

constexpr GameplayLayout ComputeGameplayLayout(int frame_w, int frame_h) noexcept {
    const int w = frame_w < 640 ? 640 : frame_w;
    const int h = frame_h < 480 ? 480 : frame_h;
    const int vw = w - 192;
    const int vh = h - 32;
    const int bottom_dy = h - 480;
    constexpr int build_row_h = 50;
    const int build_extra_rows = bottom_dy / build_row_h;
    const int build_extra_h = build_extra_rows * build_row_h;
    return {w, h, vw, vh, (vw - 448) / 2, w - 640, bottom_dy, (vw - 448) / 2, (vh - 448) / 2,
            build_extra_rows, build_extra_h, 250 + build_extra_h, 314 + build_extra_h};
}

constexpr GRAPH_CLIP_RECT GameplayViewportRect(const GameplayLayout& layout) noexcept {
    return {0, 32, layout.view_w, layout.view_h};
}

} // namespace dk
