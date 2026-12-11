#include "render/graph_records.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_config.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_map_popup.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"
#include "menus/mm_instant_slider_layout.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

namespace {
using namespace dk;
using namespace dk::mm_instant;
using namespace dk::portmaster;

struct Arena {
    LegacyAddressSpace& memory;
    LegacyRef<void> address;
    Arena(LegacyAddressSpace& m, std::size_t size) : memory(m), address(m.allocate(size)) {}
    ~Arena() { memory.release(address); }
    template<class T> T* as() { return memory.get(LegacyRef<T>{address.value}); }
};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Test>
void rejects(Test test) {
    try { test(); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("invalid widget method resolved");
}

int width(const NativeRect* rect) { return rect->coordinates.width; }
int sum(const NativePoint* point, int offset) { return point->x + point->y + offset; }
int layer_event(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) { return event + 1; }

void verify(EnginePlatform& platform) {
    auto& memory = platform.memory();
    Arena table(memory, 3 * sizeof(WidgetSlot));
    auto* const slots = table.as<WidgetSlot>();
    store_word(slots, platform.register_callback(&width));
    store_word(slots + 1, platform.register_callback(&sum));
    store_word(slots + 2, 0);
    Arena text(memory, 5), palette(memory, 16), descriptor(memory, sizeof(TILE_BITMAP));
    std::memcpy(text.as<char>(), "2bah", 5);
    auto* const pixels = std::construct_at(descriptor.as<TILE_BITMAP>());
    Bitmap bitmap{{slots, {1, 2, 220, 162}}, {text.as<char>(), 5, 4}, pixels, 3, palette.as<std::uint8_t>(), 2};
    InterfaceFont font{palette.as<std::uint8_t>(), 1, 6};
    ButtonPoint button_point{slots, 220, 13};
    InterfaceRemap remap{palette.as<std::uint8_t>(), 4};
    const auto* bytes = reinterpret_cast<const std::byte*>(&bitmap);
    require(load_word(bytes) == table.address.value && load_word(bytes + 0x14) == text.address.value &&
            load_word(bytes + 0x18) == 5 && load_word(bytes + 0x1C) == 4 &&
            load_word(bytes + 0x20) == descriptor.address.value && load_word(bytes + 0x24) == 3 &&
            load_word(bytes + 0x28) == palette.address.value && load_word(bytes + 0x2C) == 2 &&
            std::strcmp(bitmap.filename.data.get(), "2bah") == 0 && bitmap.pixels.get() == pixels &&
            font.remap.get() == remap.table.get() && font.remap_offset == 1 && remap.offset == 4 &&
            button_point.x == 220 && button_point.y == 13, "bitmap/font/point legacy bytes and data references");
    NativePoint point{slots, 9, 11};
    require(widget_method<decltype(&width)>(bitmap.rect.vtable, 0)(&bitmap.rect) == 220 &&
            widget_method<decltype(&sum)>(point.vtable, 4)(&point, 3) == 23, "typed table dispatch");
    rejects([&] { widget_method<decltype(&width)>(point.vtable, 4); });
    rejects([&] { widget_method<decltype(&width)>(point.vtable, 2); });
    rejects([&] { widget_method<decltype(&width)>(point.vtable, 8); });
    rejects([&] { widget_method<decltype(&width)>(point.vtable, 12); });
    rejects([&] { widget_method<decltype(&width)>(WidgetTable{}, 0); });

    Arena layers(memory, sizeof(Layer) * 2);
    auto* parent = std::construct_at(layers.as<Layer>());
    auto* child = std::construct_at(parent + 1);
    parent->child = child;
    child->parent = parent;
    child->rect = bitmap.rect;
    child->event = &layer_event;
    child->flags = 0x6000;
    const auto* layer_bytes = reinterpret_cast<const std::byte*>(child);
    require(load_word(layer_bytes + 0x0C) == layers.address.value &&
            load_word(layer_bytes + 0x10) == table.address.value &&
            load_word(layer_bytes + 0x24) == 0x6000 &&
            parent->child.get() == child && child->parent.get() == parent &&
            child->event(nullptr, 9, nullptr) == 10, "layer links and native event callback retain four-byte slots");

    Arena row_storage(memory, sizeof(ScrollItem) * 2);
    auto* first = std::construct_at(row_storage.as<ScrollItem>());
    auto* last = std::construct_at(memory.get(LegacyRef<ScrollItem>{
        memory.offset(row_storage.address.value, sizeof(ScrollItem))}));
    first->next = last;
    last->previous = first;
    first->flags = 0x200;
    first->rect = bitmap.rect;
    require(first->next.get() == last && last->previous.get() == first &&
            load_word(reinterpret_cast<const std::byte*>(first) + 0x20) == 0x200 &&
            widget_method<decltype(&width)>(first->rect.vtable, 0)(&first->rect) == 220,
            "adjacent scroll items retain legacy links, rect and flags");

    using Slider = slider_layout::Record<WidgetTable, StoredData<Layer>, NativeRect, WidgetCallback<LayerEvent>,
                                         String, StoredData<Desktop>, StoredData<int>, NativePoint>;
    static_assert(slider_layout::check_layout<Slider>());
    Arena values(memory, 3 * sizeof(int));
    auto* const data = std::construct_at(values.as<std::array<int, 3>>(), std::array{4, 12, 6});
    Slider slider{};
    slider.rect = bitmap.rect;
    slider.position = &(*data)[0];
    slider.total = &(*data)[1];
    slider.page = &(*data)[2];
    slider.orientation = 1;
    slider_layout::recalculate(slider, [](const auto& ref) { return ref.get(); });
    require(slider.thumb_length == 81 && slider.thumb_offset == 54, "existing slider math with shared four-byte records");

    Arena control_storage(memory, ti_scrollbox_size);
    auto* control = ConstructTIScrollBox(control_storage.as<Layer>(), nullptr, "InstantMapTest",
        HighlightInstantMapRow, &bitmap, &bitmap.rect, &button_point, 1);
    const auto slot = load_word(reinterpret_cast<std::byte*>(control) + 0x28);
    require(slot == platform.register_callback(&HighlightInstantMapRow) &&
            platform.resolve_callback<LayerEvent>(slot) == &HighlightInstantMapRow &&
            widget_method<decltype(&mm_instant_ui::scrollbox_update)>(control->vtable, 0x14) ==
                &mm_instant_ui::scrollbox_update,
            "stock scrollbox uses the typed Instant Action row callback and update table");
    DestroyTIScrollBox(control, nullptr);

    ConfigTree config{};
    int value = 75;
    ConfigWriteInt(&config, nullptr, "Repeat", &value);
    value = 0;
    ConfigReadInt(&config, nullptr, "Repeat", &value);
    require(value == 75 && config.count == 1, "stock config tree retains integer through four-byte nodes");
    DestroyConfigTreeNodes(&config);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform platform(argv[1]);
    verify(platform);
    std::puts("PASS native MM widget record layout, typed callbacks, row links and slider");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
