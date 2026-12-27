#include "render/sortdisp.h"
#include "core/debug.h"
#include "core/error.h"
#include "render/phaseeff.h"
#include "save/save.h"
#include "save/saveget.h"
#include "render/swave.h"

#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/enhanced_visuals.h"
#include "render/graph.h"
#include "render/sprite.h"
#include "world/fog.h"

#include <algorithm>
#include <array>
#include <bit>
#include <string_view>

namespace dk {
namespace {

constexpr unsigned bucket_count = display_bucket_count;
constexpr unsigned team_mask = 0x3FU;
constexpr unsigned frame_mask = 0xFFC0U;
constexpr unsigned orientation_mask = 0x00FF0000U;
constexpr unsigned visible_flag = 0x01000000U;
constexpr unsigned layer_mask = 0x7E000000U;
constexpr unsigned copy_flag = 0x80000000U;
constexpr unsigned render_type_mask = 0x3C0U;

inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline int& view_pixel_y() noexcept { return ::dk::view_pixel_origin.y; }
inline int& view_tile_x() noexcept { return ::dk::view_tile_coordinates.x; }
inline int& view_tile_y() noexcept { return ::dk::view_tile_coordinates.y; }
inline int& view_offset_x() noexcept { return ::dk::view_subtile_offset.x; }
inline int& view_offset_y() noexcept { return ::dk::view_subtile_offset.y; }
inline auto& dirty_grid() noexcept { return ::dk::map_dirty_grid; }
inline auto& clip_rect() noexcept { return ::dk::map_clip_rectangle; }


void debug_assert(int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(
        line, file, condition);
}

int add(int first, int second) {
    return std::bit_cast<int>(static_cast<unsigned>(first) + static_cast<unsigned>(second));
}

int subtract(int first, int second) {
    return std::bit_cast<int>(static_cast<unsigned>(first) - static_cast<unsigned>(second));
}

int tile_origin(int tile) {
    return std::bit_cast<int>(static_cast<unsigned>(tile) * 24U);
}

unsigned bucket(int y) {
    // List maintenance shifts unsigned Y; the display window instead divides signed Y.
    const unsigned index = static_cast<unsigned>(y) >> 6;
    return index < bucket_count ? index : bucket_count - 1;
}

unsigned team(const DISPLAY_ELEMENT* element) { return element->flags & team_mask; }
unsigned frame(const DISPLAY_ELEMENT* element) { return (element->flags & frame_mask) >> 6; }
unsigned orientation(const DISPLAY_ELEMENT* element) { return (element->flags & orientation_mask) >> 16; }
unsigned layer(const DISPLAY_ELEMENT* element) { return (element->flags & layer_mask) >> 25; }
unsigned height(const DISPLAY_ELEMENT* element) { return element->render_flags & 0x3FU; }
unsigned render_type(const DISPLAY_ELEMENT* element) {
    return (element->render_flags & render_type_mask) >> 6;
}

void get_hotspot(const DISPLAY_ELEMENT* element, int& x, int& y) {
    Sprite_Hotspot(element->sprite, 0, frame(element), orientation(element), &x, &y);
}

int sort_bottom(const DISPLAY_ELEMENT* element) {
    int hot_x{}, hot_y{};
    get_hotspot(element, hot_x, hot_y);
    return add(element->y, hot_y);
}

int compare(const DISPLAY_ELEMENT* first, const DISPLAY_ELEMENT* second) {
    const int first_bottom = sort_bottom(first);
    const int second_bottom = sort_bottom(second);
    return second_bottom > first_bottom ? -1 : second_bottom != first_bottom;
}

DISPLAY_ELEMENT* allocate() {
    auto* element = static_cast<DISPLAY_ELEMENT*>(dk_calloc(1, sizeof(DISPLAY_ELEMENT)));
    if (!element) {
        error_file() = original_data::str_005EA0E4;
        error_line() = 0x36;
        ::dk::_error(3, original_data::str_005EA10C);
    }
    return element;
}

void free_element(DISPLAY_ELEMENT* element) {
    if (::dk::enhanced_visuals) motion::erase(element);
    void* allocation = element;
    dk_free(&allocation);
}

void free_list(DISPLAY_ELEMENT* element) {
    while (element) {
        auto* next = element->next;
        if (element == next) debug_assert(0x56, original_data::str_005EA134, original_data::str_005EA11C);
        free_element(element);
        element = next;
    }
}

void cut(DISPLAY_ELEMENT* element) {
    if (element->previous) {
        element->previous->next = element->next;
    } else {
        display_layers()[layer(element)][bucket(element->y)] = element->next;
    }
    if (element->next) element->next->previous = element->previous;
    if (element->previous && element->next == element->previous) {
        debug_assert(0x190, original_data::str_005EA190, original_data::str_005EA15C);
    }
}

void delete_element(DISPLAY_ELEMENT* element) {
    cut(element);
    if (element->connected_previous) {
        element->connected_previous->connected_next = element->connected_next;
    }
    if (element->connected_next) {
        element->connected_next->connected_previous = element->connected_previous;
    }
    free_element(element);
}

void unlink_for_shift(DISPLAY_ELEMENT* element) {
    if (element->connected_next) {
        element->connected_next->connected_previous = element->connected_previous;
    }
    if (element->connected_previous) {
        element->connected_previous->connected_next = element->connected_next;
    }
}

void connect_after(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* related) {
    if (related->connected_next) related->connected_next->connected_previous = element;
    element->connected_next = related->connected_next;
    element->connected_previous = related;
    related->connected_next = element;
}

void connect_before(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* related) {
    if (related->connected_previous) related->connected_previous->connected_next = element;
    element->connected_previous = related->connected_previous;
    element->connected_next = related;
    related->connected_previous = element;
}

void paste_from_head(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* next, unsigned target_layer) {
    DISPLAY_ELEMENT* previous = nullptr;
    while (next && compare(element, next) > 0) {
        previous = next;
        next = next->next;
    }
    Sortdisp_PasteElement(previous, element, next, target_layer);
}

DISPLAY_ELEMENT* add_element(SPRITE* sprite, unsigned team_id, unsigned frame_id,
    unsigned rotation, int x, int y, unsigned target_layer, unsigned z, unsigned copy) {
    auto* element = allocate();
    element->x = x;
    element->y = y;
    element->sprite = sprite;
    element->flags = (team_id & team_mask) | ((frame_id << 6) & frame_mask)
        | ((rotation << 16) & orientation_mask) | visible_flag
        | ((target_layer << 25) & layer_mask) | (copy << 31);
    element->render_flags = z & 0x3FU;
    paste_from_head(element, display_layers()[target_layer][bucket(y)], target_layer);
    if (::dk::enhanced_visuals) motion::record_spawn(element);
    return element;
}

void turn_off(DISPLAY_ELEMENT* element) {
    for (; element; element = element->connected_next) element->flags &= ~visible_flag;
}

struct TallFoliageCache {
    std::array<const SPRITE*, 8> sprites{};
    std::size_t count{};
    int overlay_types_seen = -1;
};

TallFoliageCache tall_foliage_cache{};

} // namespace

DISPLAY_ELEMENT* Sortdisp_AllocDisplayElement() {
    return allocate();
}

void Sortdisp_Init() {
    for (auto& buckets : display_layers()) {
        buckets = static_cast<DISPLAY_ELEMENT**>(dk_malloc(bucket_count * sizeof(*buckets)));
        for (unsigned i = 0; i < bucket_count; ++i) buckets[i] = nullptr;
    }
}

void Sortdisp_FreeList(DISPLAY_ELEMENT* head) {
    free_list(head);
}

void Sortdisp_FreeLists() {
    tall_foliage_cache = {};
    motion::clear();
    for (auto& buckets : display_layers()) {
        for (unsigned i = 0; i < bucket_count; ++i) {
            free_list(buckets[i]);
            buckets[i] = nullptr;
        }
        dk_free(reinterpret_cast<void**>(&buckets));
        buckets = nullptr;
    }
}

DISPLAY_ELEMENT* Sortdisp_AddElement(SPRITE* sprite, DISPLAY_ELEMENT* related,
    unsigned team, unsigned frame, unsigned orientation, int x, int y, unsigned layer, unsigned height) {
    return Sortdisp_AddElementAfter(sprite, related, team, frame, orientation, x, y, layer, height, 1);
}

DISPLAY_ELEMENT* Sortdisp_AddElementAfter(SPRITE* sprite, DISPLAY_ELEMENT* related,
    unsigned team, unsigned frame, unsigned orientation, int x, int y, unsigned layer, unsigned height,
    unsigned copy) {
    auto* element = add_element(sprite, team, frame, orientation, x, y, layer, height, copy);
    if (related) connect_after(element, related);
    return element;
}

DISPLAY_ELEMENT* Sortdisp_AddElementBefore(SPRITE* sprite, DISPLAY_ELEMENT* related,
    unsigned team, unsigned frame, unsigned orientation, int x, int y, unsigned layer, unsigned height,
    unsigned copy) {
    auto* element = add_element(sprite, team, frame, orientation, x, y, layer, height, copy);
    if (related) connect_before(element, related);
    return element;
}

void Sortdisp_ShiftBefore(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* related) {
    unlink_for_shift(element);
    connect_before(element, related);
}

void Sortdisp_ShiftAfter(DISPLAY_ELEMENT* element, DISPLAY_ELEMENT* related) {
    unlink_for_shift(element);
    connect_after(element, related);
}

DISPLAY_ELEMENT* Sortdisp_CopySeries(DISPLAY_ELEMENT* element) {
    DISPLAY_ELEMENT* first = nullptr;
    DISPLAY_ELEMENT* previous = nullptr;
    for (; element; element = element->connected_next) {
        if (!(element->flags & copy_flag)) continue;
        auto* copy = Sortdisp_AddElementAfter(element->sprite, previous, team(element), frame(element),
            orientation(element), element->x, element->y, layer(element), height(element), 1);
        if (!previous) first = copy;
        if (!(element->flags & visible_flag)) turn_off(copy);
        previous = copy;
    }
    return first;
}

// The cross-build match at 0047C229 is after the frame setup and first flags load.
int Sortdisp_Test(const DISPLAY_ELEMENT* first, const DISPLAY_ELEMENT* second) {
    return compare(first, second);
}

void Sortdisp_AdjustDisplayOrder(DISPLAY_ELEMENT* element, int y) {
    auto* next = element->next;
    auto* previous = element->previous;
    const auto new_bucket = bucket(y);
    if (bucket(element->y) != new_bucket) {
        cut(element);
        element->y = y;
        const auto target_layer = layer(element);
        paste_from_head(element, display_layers()[target_layer][new_bucket], target_layer);
        return;
    }

    element->y = y;
    while (next && compare(element, next) > 0) {
        previous = next;
        next = next->next;
    }
    while (previous && compare(previous, element) > 0) {
        next = previous;
        previous = previous->previous;
    }
    cut(element);
    Sortdisp_PasteElement(previous, element, next, layer(element));
}

void Sortdisp_CutElement(DISPLAY_ELEMENT* element) {
    cut(element);
}

void Sortdisp_DeleteElement(DISPLAY_ELEMENT* element) {
    if (element) delete_element(element);
}

// 0047C729 is after the prologue and the null test consumed at 0047C72C.
void Sortdisp_DeleteConnected(DISPLAY_ELEMENT* element) {
    while (element) {
        auto* next = element->connected_next;
        delete_element(element);
        element = next;
    }
}

void Sortdisp_PasteElement(DISPLAY_ELEMENT* previous, DISPLAY_ELEMENT* element,
    DISPLAY_ELEMENT* next, unsigned target_layer) {
    if (previous && previous == next) debug_assert(0x1C0, original_data::str_005EA1E8, original_data::str_005EA1B8);
    if (next) {
        if (next->previous == next) debug_assert(0x1C4, original_data::str_005EA234, original_data::str_005EA210);
        element->next = next;
        element->previous = next->previous;
        if (previous) {
            previous->next = element;
        } else {
            display_layers()[target_layer][bucket(element->y)] = element;
        }
        next->previous = element;
    } else if (previous) {
        previous->next = element;
        element->next = nullptr;
        element->previous = previous;
    } else {
        display_layers()[target_layer][bucket(element->y)] = element;
        element->previous = nullptr;
        element->next = nullptr;
    }
    if (element->previous && element->next == element->previous) {
        debug_assert(0x1E3, original_data::str_005EA290, original_data::str_005EA25C);
    }
}

void Sortdisp_UpdateSprite(DISPLAY_ELEMENT* element, SPRITE* sprite) { element->sprite = sprite; }

SPRITE* Sortdisp_GetSprite(const DISPLAY_ELEMENT* element) { return element->sprite; }

void Sortdisp_UpdateXY(DISPLAY_ELEMENT* element, int x, int y) {
    const int old_y = element->y;
    if (::dk::enhanced_visuals && (element->x != x || old_y != y)) motion::record_update(element, x, y);
    element->x = x;
    if (old_y != y) Sortdisp_AdjustDisplayOrder(element, y);
}

void Sortdisp_UpdateTeam(DISPLAY_ELEMENT* element, unsigned team) {
    element->flags = (element->flags & ~team_mask) | (team & team_mask);
}

void Sortdisp_UpdateFrame(DISPLAY_ELEMENT* element, unsigned frame) {
    element->flags = (element->flags & ~frame_mask) | ((frame << 6) & frame_mask);
}

void Sortdisp_UpdateOrientation(DISPLAY_ELEMENT* element, unsigned orientation) {
    element->flags = (element->flags & ~orientation_mask) | ((orientation << 16) & orientation_mask);
}

void Sortdisp_UpdateRenderType(DISPLAY_ELEMENT* element, unsigned type) {
    element->render_flags = (element->render_flags & ~render_type_mask) | ((type << 6) & render_type_mask);
}

void Sortdisp_UpdateLayer(DISPLAY_ELEMENT* element, unsigned target_layer) {
    cut(element);
    element->flags = (element->flags & ~layer_mask) | ((target_layer << 25) & layer_mask);
    Sortdisp_PasteElement(nullptr, element, display_layers()[target_layer][bucket(element->y)], target_layer);
    Sortdisp_AdjustDisplayOrder(element, element->y);
}

namespace {

enum class LayerPass { All, WithoutTall, MergeTall };

bool is_tall_foliage_name(std::string_view name) {
    if (name.size() != 5) return false;
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return lower(name[0]) == 't' && lower(name[1]) == 'r' && lower(name[2]) == 'e' &&
           lower(name[3]) == 'e' && name[4] >= '1' && name[4] <= '6' && name[4] != '5';
}

void refresh_tall_foliage_cache() {
    const int count = overlay_type_count();
    if (tall_foliage_cache.overlay_types_seen == count) return;
    tall_foliage_cache.count = 0;
    for (int i = 0; i < count; ++i) {
        const auto& type = overlay_types()[i];
        if (!type.sprite || !is_tall_foliage_name(type.lookup_name)) continue;
        if (tall_foliage_cache.count < tall_foliage_cache.sprites.size())
            tall_foliage_cache.sprites[tall_foliage_cache.count++] = type.sprite;
    }
    tall_foliage_cache.overlay_types_seen = count;
}

bool is_tall_foliage_sprite(const SPRITE* sprite) {
    for (std::size_t i = 0; i < tall_foliage_cache.count; ++i)
        if (tall_foliage_cache.sprites[i] == sprite) return true;
    return false;
}

template<bool UseFoliageCache>
bool tall_series(const DISPLAY_ELEMENT* head) {
    const auto effect = render_type(head);
    if (!head->sprite || head->connected_previous || effect == 2 || effect == 7) return false;
    if constexpr (UseFoliageCache) {
        return foliage::sprite_kind(head->sprite) == foliage::Kind::Tall;
    } else {
        return is_tall_foliage_sprite(head->sprite);
    }
}

template<bool UseFoliageCache, class Draw>
bool draw_merged(DISPLAY_ELEMENT* const* layer3, DISPLAY_ELEMENT* const* layer2,
                 unsigned first_bucket, unsigned last_bucket, const Draw& draw) {
    struct Cursor {
        DISPLAY_ELEMENT* head;
        int bottom;
        unsigned order;
    };
    // Each bucket is sorted internally, but its index uses raw Y, not the
    // hotspot-adjusted bottom. Merge every visible stream across bucket edges.
    std::array<Cursor, 2 * bucket_count> pending;
    auto end = pending.begin();
    const auto advance = [](Cursor& cursor, DISPLAY_ELEMENT* next) {
        for (; next; next = next->next) {
            if (!next->sprite || next->connected_previous) continue;
            if (cursor.order < bucket_count && !tall_series<UseFoliageCache>(next)) continue;
            cursor.head = next;
            cursor.bottom = sort_bottom(next);
            return true;
        }
        return false;
    };
    for (unsigned i = first_bucket; i <= last_bucket; ++i) {
        end->order = i;
        if (advance(*end, layer2[i])) ++end;
    }
    if (end == pending.begin()) return false;
    for (unsigned i = first_bucket; i <= last_bucket; ++i) {
        end->order = i + bucket_count;
        if (advance(*end, layer3[i])) ++end;
    }
    const auto later = [](const Cursor& a, const Cursor& b) {
        // Keep tall foliage behind Layer 3 on exact ties.
        return a.bottom != b.bottom ? a.bottom > b.bottom : a.order > b.order;
    };
    std::make_heap(pending.begin(), end, later);
    while (end != pending.begin()) {
        std::pop_heap(pending.begin(), end, later);
        auto& current = *--end;
        auto* next = current.head->next;
        draw(current.head);
        if (advance(current, next)) std::push_heap(pending.begin(), ++end, later);
    }
    return true;
}

template<bool Enhanced, bool Wind = Enhanced, LayerPass Pass = LayerPass::All>
void display_list(DISPLAY_ELEMENT** const* layer, TILE_BITMAP* backbuffer, foliage::Frame wind = {},
                  int fog_team = -1, DISPLAY_ELEMENT* const* trees = nullptr) {
    const auto* clip = clip_rect();
    const int left = clip->x;
    const int top = clip->y;
    const int right = add(left, clip->width);
    const int pixel_y = view_pixel_y();
    const int clip_height = clip_rect()->height;
    const int bottom = add(top, clip_height);
    const int view_bottom = add(pixel_y, clip_height);
    int reach = Sprite_MaxYSize();
    if constexpr (Enhanced) reach += motion::max_step;
    if constexpr (Wind) reach += std::max(wind.padding, wildlife::tree_margin);

    int first_bucket = 0;
    if (subtract(pixel_y, reach) / 64 >= 0) first_bucket = subtract(pixel_y, reach) / 64;
    int last_bucket = bucket_count - 1;
    if (add(view_bottom, reach) / 64 <= last_bucket) last_bucket = add(view_bottom, reach) / 64;
    if (static_cast<unsigned>(last_bucket) < static_cast<unsigned>(first_bucket)) return;

    const auto draw_series = [&](DISPLAY_ELEMENT* head) {
        for (auto* element = head; element; element = element->connected_next) {
            if (!(element->flags & visible_flag)) continue;
            auto* sprite = element->sprite;
            const int frame_id = frame(element);
            const int rotation = orientation(element);
            int hotspot_x{}, hotspot_y{};
            Sprite_Hotspot(sprite, 0, frame_id, rotation, &hotspot_x, &hotspot_y);
            const int screen_x = subtract(0, add(add(tile_origin(view_tile_x()), hotspot_x), view_offset_x()));
            const int screen_y = subtract(32, add(add(tile_origin(view_tile_y()), hotspot_y), view_offset_y()));
            auto [world_x, world_y] = [&] {
                if constexpr (Enhanced) {
                    const motion::DrawRegion draw{{screen_x, screen_y}, sprite->width, sprite->height,
                                                  *clip, dirty_grid()};
                    return motion::position(element, &draw);
                } else {
                    return motion::Position{element->x, element->y};
                }
            }();
            const int x = add(world_x, screen_x), y = add(world_y, screen_y);
            if constexpr (Wind) {
                const int width = sprite->width, height = sprite->height;
                const int margin = std::max(wind.padding, wildlife::tree_margin);
                if (right <= x - margin || bottom <= y - margin ||
                    x + width + margin <= left || y + height + margin <= top) continue;
                const auto kind = foliage::sprite_kind(sprite);
                const int type = render_type(element);
                if (kind == foliage::Kind::Tall && type != 7) {
                    wildlife::observe_tree(world_x, world_y, static_cast<float>(std::max(12, hotspot_y - height / 5)));
                }
                if (kind != foliage::Kind::None && type != 7 &&
                    x - wind.padding < right && y - wind.padding < bottom &&
                    x + width + wind.padding > left && y + height + wind.padding > top) {
                    const int caps = Sprite_Caps(sprite);
                    if ((caps == 0 || caps == 1) && fog_team >= 0) {
                        const int l = std::max(left, x - wind.padding);
                        const int t = std::max(top, y - wind.padding);
                        const int r = std::min(right, x + width + wind.padding);
                        const int b = std::min(bottom, y + height + wind.padding);
                        if (Fog_OpaqueShroudCovers(fog_team, {l, t, r - l, b - t})) continue;
                    }
                    if ((caps == 0 || caps == 1) &&
                        foliage::draw(backbuffer, clip, dirty_grid(), x, y,
                            Sprite_Pixmap(sprite, frame_id, rotation), width, height,
                            Sortdisp_GetPalette(element), caps, type, kind,
                            foliage::wind_at(world_x, world_y, wind.seconds),
                            wildlife::foliage_impulse(world_x, world_y, wind.seconds))) continue;
                }
            }
            if (right <= x || bottom <= y) continue;
            const int width = sprite->width;
            const int height = sprite->height;
            if (add(x, width) < left || add(y, height) < top) continue;
            const int type = render_type(element);
            const int caps = Sprite_Caps(sprite);
            const auto* colors = Sortdisp_GetPalette(element);
            const auto* pixels = Sprite_Pixmap(sprite, frame_id, rotation);
            Graph_BmpRleSpriteRender(backbuffer, clip_rect(), dirty_grid(), x, y, pixels,
                width, height, colors, caps, type);
            if constexpr (Enhanced) {
                // Include cloaked, decoy and stippled units. Native shadows
                // only shade the surface below them and never occlude it.
                if (fog_team >= 0 && caps == 0 && type <= 8 && type != 2 && type != 7)
                    visuals::record_sprite(head, x, y, pixels, width, height);
            }
        }
    };
    if constexpr (Pass == LayerPass::MergeTall) {
        if (draw_merged<Enhanced && Wind>(*layer, trees, first_bucket, last_bucket, draw_series)) return;
    }
    for (auto i = static_cast<unsigned>(first_bucket); i <= static_cast<unsigned>(last_bucket); ++i) {
        for (auto* head = (*layer)[i]; head;) {
            auto* next = head->next;
            if (head->sprite && !head->connected_previous) {
                if constexpr (Pass == LayerPass::WithoutTall) {
                    if (!tall_series<Enhanced && Wind>(head)) draw_series(head);
                } else {
                    draw_series(head);
                }
            }
            head = next;
        }
    }
}

template<bool Enhanced, bool Wind = Enhanced>
void display_all_layers(foliage::Frame wind = {}, int fog_team = -1) {
    if constexpr (!(Enhanced && Wind)) refresh_tall_foliage_cache();
    auto& layers = display_layers();
    display_list<Enhanced, Wind>(&layers[0], Backbuf_GetBackbuffer(), wind, fog_team);
    ::dk::Swaves_Draw();
    for (unsigned i = 1; i < sizeof(layers) / sizeof(layers[0]); ++i) {
        if (i == 2) {
            display_list<Enhanced, Wind, LayerPass::WithoutTall>(&layers[i], Backbuf_GetBackbuffer(), wind, fog_team);
            continue;
        }
        if (i == 3) {
            display_list<Enhanced, Wind, LayerPass::MergeTall>(
                &layers[i], Backbuf_GetBackbuffer(), wind, fog_team, layers[2]);
            continue;
        }
        display_list<Enhanced, Wind>(&layers[i], Backbuf_GetBackbuffer(), wind, fog_team);
    }
}

} // namespace

const std::uint8_t* Sortdisp_GetPalette(const DISPLAY_ELEMENT* element) {
    constexpr unsigned page_size = 256;
    constexpr unsigned remap_slots = sizeof(palette_remaps) / page_size;
    static_assert((team_mask + 1 - remap_slots) * page_size <= shade_palette_bytes);
    const auto slot = team(element);
    return slot < remap_slots ? palette_remaps + slot * page_size
                             : shade_palette_storage + (slot - remap_slots) * page_size;
}

void Sortdisp_DisplayList(DISPLAY_ELEMENT** const* layer) {
    Sortdisp_DisplayListToBitmap(layer, Backbuf_GetBackbuffer());
}

void Sortdisp_DisplayListToBitmap(DISPLAY_ELEMENT** const* layer, TILE_BITMAP* target) {
    if (::dk::enhanced_visuals) {
        const auto wind = foliage::begin_frame();
        if (wind.padding) {
            display_list<true>(layer, target, wind);
        } else {
            display_list<true, false>(layer, target);
        }
        return;
    }
    display_list<false>(layer, target);
}

void Sortdisp_DisplayLists(int fog_team) {
    ::dk::PhaseEff_Draw();
    if (::dk::enhanced_visuals) {
        const auto wind = foliage::begin_frame();
        const int camera_x = tile_origin(view_tile_x()) + view_offset_x();
        const int camera_y = tile_origin(view_tile_y()) + view_offset_y();
        auto* backbuffer = Backbuf_GetBackbuffer();
        visuals::begin_sprites(*backbuffer, *clip_rect(), fog_team);
        if (fog_team >= 0)
            atmosphere::draw_treads(*backbuffer, *clip_rect(), dirty_grid(), camera_x, camera_y - 32,
                                    fog_team, wind.seconds);
        if (wind.padding) {
            display_all_layers<true>(wind, fog_team);
            wildlife::draw_birds(*backbuffer, *clip_rect(), dirty_grid(), camera_x, camera_y, wind.seconds);
        } else {
            display_all_layers<true, false>(wind, fog_team);
        }
        if (fog_team >= 0) {
            atmosphere::draw_weather(*backbuffer, *clip_rect(), dirty_grid(), camera_x, camera_y - 32,
                                     fog_team, wind.seconds);
            atmosphere::draw_assembly(*backbuffer, *clip_rect(), dirty_grid(), camera_x, camera_y - 32,
                                      fog_team, wind.seconds);
            visuals::record_gameplay(fog_team);
        }
        // Screen row 32 is the top of the map view, as in sprite and fog drawing.
        visuals::record_sky(*clip_rect(), camera_x, camera_y - 32,
                            tile_origin(map_width()), tile_origin(map_height()), wind.seconds);
        return;
    }
    display_all_layers<false>();
}

void Sortdisp_GetXY(const DISPLAY_ELEMENT* element, int* x, int* y) {
    *x = element->x;
    *y = element->y;
}

void Sortdisp_GetExtent(const DISPLAY_ELEMENT* element, int* left, int* top,
    int* right, int* bottom) {
    if (!element) debug_assert(0x2AE, original_data::str_005EA2C0, original_data::str_005EA2B8);
    if (!left) debug_assert(0x2AF, original_data::str_005EA2F0, original_data::str_005EA2E8);
    if (!top) debug_assert(0x2B0, original_data::str_005EA320, original_data::str_005EA318);
    if (!right) debug_assert(0x2B1, original_data::str_005EA350, original_data::str_005EA348);
    if (!bottom) debug_assert(0x2B2, original_data::str_005EA380, original_data::str_005EA378);
    const int x = element->x;
    const int y = element->y;
    const auto* sprite = element->sprite;
    if (!sprite) {
        *left = x;
        *top = y;
        *right = x;
        *bottom = y;
        return;
    }
    int hotspot_x{}, hotspot_y{};
    get_hotspot(element, hotspot_x, hotspot_y);
    *left = subtract(x, hotspot_x);
    *top = subtract(y, hotspot_y);
    const int width = Sprite_XSize(sprite);
    *right = add(*left, width);
    const int height = Sprite_YSize(sprite);
    *bottom = add(*top, height);
}

int Sortdisp_GetTeam(const DISPLAY_ELEMENT* element) {
    return team(element);
}

int Sortdisp_GetFrame(const DISPLAY_ELEMENT* element) {
    return frame(element);
}

int Sortdisp_GetLayer(const DISPLAY_ELEMENT* element) {
    return layer(element);
}

int Sortdisp_GetHeight(const DISPLAY_ELEMENT* element) {
    return height(element);
}

int Sortdisp_GetOrientation(const DISPLAY_ELEMENT* element) {
    return orientation(element);
}

int Sortdisp_GetRenderType(const DISPLAY_ELEMENT* element) {
    return render_type(element);
}

int Sortdisp_CheckOn(const DISPLAY_ELEMENT* element) {
    return (element->flags & visible_flag) != 0;
}

void Sortdisp_TurnOn(DISPLAY_ELEMENT* element) {
    for (; element; element = element->connected_next) element->flags |= visible_flag;
}

void Sortdisp_TurnOff(DISPLAY_ELEMENT* element) {
    turn_off(element);
}

int Sortdisp_Connected(const DISPLAY_ELEMENT* element) {
    return element->connected_previous != nullptr;
}

void Save_GetDisplay() {
    const auto save_block = &::dk::Save_Block_;
    for (auto& buckets : display_layers()) {
        save_block(1, buckets, display_bucket_save_tag, bucket_count * sizeof(*buckets));
        for (unsigned i = 0; i < bucket_count; ++i) {
            for (auto* element = buckets[i]; element; element = element->next) {
                save_block(0, element, 11, sizeof(*element));
            }
        }
    }
}

} // namespace dk
