#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace dk::mm_instant::slider_layout {

// IObj prefix followed by the IOSlider data. TISlider adds no members.
template<class Table, class Link, class Rect, class Event, class String, class Owner,
         class IntRef, class Point>
struct Record {
    Table table;
    Link sibling;
    Link child;
    Link parent;
    Rect rect;
    unsigned flags;
    Event event;
    String name;
    String secondary_name;
    Owner owner;
    IntRef position;
    IntRef total;
    IntRef step;
    IntRef page;
    int thumb_length;
    int unused_5c;
    int thumb_offset;
    std::uint8_t dragging;
    std::byte padding_65[3];
    Point grab;
    int minimum_thumb_delta;
    Link increase;
    Link decrease;
    int orientation;
};

template<class Slider>
constexpr bool check_layout() {
    static_assert(sizeof(Slider) == 0x84);
    static_assert(offsetof(Slider, rect) == 0x10);
    static_assert(offsetof(Slider, flags) == 0x24);
    static_assert(offsetof(Slider, name) == 0x2C);
    static_assert(offsetof(Slider, owner) == 0x44);
    static_assert(offsetof(Slider, position) == 0x48);
    static_assert(offsetof(Slider, total) == 0x4C);
    static_assert(offsetof(Slider, step) == 0x50);
    static_assert(offsetof(Slider, page) == 0x54);
    static_assert(offsetof(Slider, thumb_length) == 0x58);
    static_assert(offsetof(Slider, thumb_offset) == 0x60);
    static_assert(offsetof(Slider, dragging) == 0x64);
    static_assert(offsetof(Slider, grab) == 0x68);
    static_assert(offsetof(Slider, minimum_thumb_delta) == 0x74);
    static_assert(offsetof(Slider, increase) == 0x78);
    static_assert(offsetof(Slider, decrease) == 0x7C);
    static_assert(offsetof(Slider, orientation) == 0x80);
    return true;
}

template<class Slider, class Resolve>
void recalculate(Slider& item, Resolve resolve) {
    const auto& rect = item.rect.coordinates;
    const int track = item.orientation == 0 ? rect.width : item.orientation == 1 ? rect.height : 0;
    if (!item.position || !item.total) return;
    const int total = *resolve(item.total);
    const int page = *resolve(item.page);
    if (page > total || !total) {
        item.thumb_offset = 0;
        item.thumb_length = track;
        return;
    }
    const auto multiply = [](int a, int b) {
        return std::bit_cast<int>(static_cast<unsigned>(a) * static_cast<unsigned>(b));
    };
    const auto subtract = [](int a, int b) {
        return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
    };
    const int length = multiply(track, page) / total;
    item.thumb_length = (std::max)(length, 10);
    item.minimum_thumb_delta = subtract(item.thumb_length, length);
    item.thumb_offset = multiply(subtract(track, item.minimum_thumb_delta), *resolve(item.position)) / total;
}

} // namespace dk::mm_instant::slider_layout
