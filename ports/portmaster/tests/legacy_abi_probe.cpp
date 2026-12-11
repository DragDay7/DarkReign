#include "gog_data.h"
#include "legacy_address.h"
#include "menus/mm_instant_slider_layout.h"
#include "save/save_pointer_format.h"
#include "save_relocation.h"
#include "startup_image.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using namespace dk::portmaster;
namespace format = dk::save_pointer_format;
namespace slider_layout = dk::mm_instant::slider_layout;

static_assert(sizeof(void*) == 8);
static_assert(sizeof(int) == 4);
static_assert(std::endian::native == std::endian::little);

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

template<class Exception, class Action>
void rejects(Action action) {
    try { action(); } catch (const Exception&) { return; }
    throw std::runtime_error("Invalid reference accepted");
}

struct Layer;
struct Rect {
    LegacyRef<LegacyWord> vtable;
    struct { int x, y, width, height; } coordinates;
};
struct Point {
    LegacyRef<LegacyWord> vtable;
    int x, y;
};
struct String {
    LegacyRef<char> data;
    std::uint32_t capacity, length;
};
using Slider = slider_layout::Record<LegacyRef<LegacyWord>, LegacyRef<Layer>, Rect,
                                     LegacyWord, String, LegacyRef<void>, LegacyRef<int>, Point>;
static_assert(slider_layout::check_layout<Slider>());

void recalculate(LegacyAddressSpace& space, Slider& slider) {
    slider_layout::recalculate(slider, [&space](LegacyRef<int> value) { return space.get(value); });
}

void adjacent_refs_and_slider(LegacyAddressSpace& space) {
    auto* cells = space.resolve(0x005D48AB, 10);
    const std::array original_canaries{std::byte{0xAB}, std::byte{0xCD}};
    cells[0] = original_canaries[0];
    cells[9] = original_canaries[1];
    store_word(cells + 1, 0x005D48B4);
    store_word(cells + 5, 0x005D48C0);
    const std::array expected{0xAB, 0xB4, 0x48, 0x5D, 0, 0xC0, 0x48, 0x5D, 0, 0xCD};
    for (std::size_t i = 0; i < expected.size(); ++i)
        CHECK(std::to_integer<int>(cells[i]) == expected[i]);
    CHECK(space.resolve(load_word(cells + 1), 1) == cells + 9);
    CHECK(space.encode(space.resolve(load_word(cells + 5), 1)) == 0x005D48C0);
    CHECK(space.resolve(0, 1) == nullptr && space.encode(nullptr) == 0);

    struct NativeObject { int value; };
    NativeHandles<NativeObject> native_handles;
    const auto expired = native_handles.add(std::make_unique<NativeObject>(44));
    const auto retained = native_handles.add(std::make_unique<NativeObject>(12));
    native_handles.remove(expired);
    CHECK(native_handles.get({}) == nullptr && native_handles.get(retained)->value == 12);
    rejects<std::out_of_range>([&] { native_handles.get(expired); });

    struct ScrollState { int position, total, step, page; };
    const auto owner = space.allocate(sizeof(ScrollState));
    const auto control = space.allocate(sizeof(Slider));
    const auto table = space.allocate(0x40);
    const auto transient = space.allocate(32);
    auto* state = std::construct_at(space.get(LegacyRef<ScrollState>{owner.value}), 16, 100, 3, 8);
    auto* slider = std::construct_at(space.get(LegacyRef<Slider>{control.value}));
    slider->table = {table.value};
    slider->owner = owner;
    slider->orientation = 1;
    slider->rect.coordinates = {40, 16, 10, 80};
    slider->position = space.reference(&state->position);
    slider->total = {space.offset(owner.value, offsetof(ScrollState, total))};
    slider->step = space.reference(&state->step);
    slider->page = space.reference(&state->page);
    CHECK(space.get(slider->total) == &state->total);
    CHECK(space.reference(space.get(slider->total)) == slider->total);
    CHECK(space.offset(slider->step.value, -8) == slider->position.value);
    rejects<std::out_of_range>([&] { space.offset(owner.value, -1); });
    rejects<std::out_of_range>([&] { space.offset(owner.value, sizeof(ScrollState)); });
    rejects<std::invalid_argument>([&] { space.get(LegacyRef<int>{owner.value + 1}); });
    rejects<std::out_of_range>([&] { space.encode(&space); });
    space.release(transient);
    rejects<std::out_of_range>([&] { space.resolve(transient.value, 1); });
    CHECK(*space.get(slider->page) == 8);

    constexpr LegacyWord recalc_id = 0x005AA100;
    NativeFunctions<decltype(&recalculate)> functions;
    functions.bind(recalc_id, &recalculate);
    auto* slots = space.resolve(slider->table.value, 0x40);
    store_word(slots + 0x3C, recalc_id);
    rejects<std::out_of_range>([&] { functions.slot({slots, 0x40}, 0x38); });
    rejects<std::out_of_range>([&] { functions.slot({slots, 0x40}, 0x3D); });
    const auto recalc = functions.slot({slots, 0x40}, 0x3C);
    recalc(space, *slider);
    CHECK(slider->thumb_length == 10 && slider->minimum_thumb_delta == 4 && slider->thumb_offset == 12);
    state->position = 41;
    recalc(space, *slider);
    CHECK(slider->thumb_offset == 31);
    space.release(table);
    space.release(control);
    space.release(owner);
}

struct Waypoint {
    std::int32_t action, x, y, delay;
    LegacyRef<Waypoint> next, previous;
};
struct Trail {
    LegacyRef<Waypoint> head, tail;
};
static_assert(sizeof(Trail) == 0x08 && offsetof(Trail, tail) == 4);
static_assert(sizeof(Waypoint) == 0x18 && offsetof(Waypoint, next) == 0x10);

void save_relocation(LegacyAddressSpace& space) {
    const auto trail = space.allocate(sizeof(Trail));
    const auto waypoint = space.allocate(sizeof(Waypoint));
    auto* trail_data = space.resolve(trail.value, sizeof(Trail));
    auto* point_data = space.resolve(waypoint.value, sizeof(Waypoint));
    store_word(trail_data, waypoint.value);
    store_word(trail_data + 4, waypoint.value);
    store_word(point_data + 8, 0x01234567);

    SaveFieldList collector(space);
    std::vector<SaveBinding> blocks;
    format::walk_trail(trail_data,
        [&](void* record, std::size_t offset, int type) {
            CHECK(type == 0x26);
            collector.add(space.offset(space.encode(record), static_cast<std::ptrdiff_t>(offset)));
        },
        [&](void* record, int type, std::size_t size) {
            CHECK(size == (type == 0x1F ? sizeof(Trail) : sizeof(Waypoint)));
            blocks.push_back({space.encode(record), format::make_id(
                static_cast<LegacyWord>(type) << 20, static_cast<LegacyWord>(blocks.size()) + 2)});
        },
        [&](void* record, std::size_t offset) -> void* {
            return space.resolve(load_word(static_cast<std::byte*>(record) + offset), 1);
        });
    const auto fields = collector.locations();
    CHECK(fields.size() == 4 && blocks.size() == 2);
    for (unsigned i = 0; i < 255; ++i) collector.add(fields[i % 4]);
    const auto repeated = collector.locations();
    CHECK(repeated.size() == 259);
    for (std::size_t i = 0; i < repeated.size(); ++i) CHECK(repeated[i] == fields[i % 4]);
    const LegacyWord overlapping[]{fields[0], fields[0] + 1};
    rejects<std::invalid_argument>([&] {
        relocate_save_fields(space, overlapping, blocks, Relocation::to_disk);
    });
    CHECK(load_word(trail_data) == waypoint.value);
    store_word(point_data + 0x14, fields[0] + 1);
    rejects<std::runtime_error>([&] { relocate_save_fields(space, fields, blocks, Relocation::to_disk); });
    CHECK(load_word(trail_data) == waypoint.value);
    store_word(point_data + 0x14, 0);
    relocate_save_fields(space, repeated, blocks, Relocation::to_disk);

    const unsigned char expected_trail[]{3, 0, 0x60, 0xF2, 3, 0, 0x60, 0xF2};
    const unsigned char expected_point[]{
        0,0,0,0, 0,0,0,0, 0x67,0x45,0x23,0x01, 0,0,0,0, 0,0,0,0xF0, 0,0,0,0xF0};
    CHECK(std::memcmp(trail_data, expected_trail, sizeof(Trail)) == 0);
    CHECK(std::memcmp(point_data, expected_point, sizeof(Waypoint)) == 0);
    space.release(trail);
    space.release(waypoint);

    // Reverse the allocation order to expose lookups keyed incorrectly by address.
    const auto new_point = space.allocate(sizeof(Waypoint));
    const auto new_trail = space.allocate(sizeof(Trail));
    CHECK(new_trail != trail && new_point != waypoint);
    trail_data = space.resolve(new_trail.value, sizeof(Trail));
    point_data = space.resolve(new_point.value, sizeof(Waypoint));
    std::memcpy(trail_data, expected_trail, sizeof(Trail));
    std::memcpy(point_data, expected_point, sizeof(Waypoint));
    const std::array loaded_fields{new_trail.value, new_trail.value + 4, new_point.value + 16, new_point.value + 20};
    const SaveBinding loaded_blocks[]{{new_point.value, 0xF2600003U}, {new_trail.value, 0xF1F00002U}};
    relocate_save_fields(space, loaded_fields, loaded_blocks, Relocation::from_disk);
    CHECK(load_word(trail_data) == new_point.value && load_word(trail_data + 4) == new_point.value);
    CHECK(load_word(point_data + 0x10) == 0 && load_word(point_data + 0x14) == 0);
    CHECK(load_word(point_data + 8) == 0x01234567);
    space.release(new_trail);
    space.release(new_point);
}

void verify_startup(const char* exe) {
    StartupImage image(exe);
    const auto original = GogData::load(exe);
    const auto inventory = gog_inventory();
    for (std::size_t i = 0; i < inventory.size(); ++i) {
        const auto& range = inventory[i];
        const auto bytes = original.bytes(i);
        CHECK(std::equal(bytes.begin(), bytes.end(), image.addresses().resolve(range.va, range.size)));
    }
    CHECK(image.crc32("123456789", 9) == 0xFC891918U);
    CHECK(image.crc32(nullptr, 0) == 0);
    std::printf("Staged GOG: %zu audited ranges match the pre-relocation image\n", inventory.size());
    adjacent_refs_and_slider(image.addresses());
    save_relocation(image.addresses());
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 2) throw std::invalid_argument("usage: legacy-abi-probe [gamedata/dkreign.exe]");
        if (argc == 2) {
            verify_startup(argv[1]);
        } else {
            std::vector<std::byte> storage(StartupImage::data_end - StartupImage::data_begin);
            LegacyAddressSpace space(StartupImage::data_begin, storage);
            adjacent_refs_and_slider(space);
            save_relocation(space);
        }
        std::puts("Adjacent refs, interior/alias lifetime, native slider callback and fresh-allocation save relocation: PASS");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
