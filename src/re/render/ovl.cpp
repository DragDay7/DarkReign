#include "render/ovl.h"
#include "render/ovl_animation_clock.h"
#include "render/anim.h"
#include "render/backbuf.h"
#include "sim/build.h"
#include "core/debug.h"
#include "render/effects.h"
#include "render/enhanced_visuals.h"
#include "core/error.h"
#include "render/expl.h"
#include "world/fog.h"
#include "render/graph.h"
#include "render/hlthexpl.h"
#include "core/id.h"
#include "core/line.h"
#include "core/timer.h"
#include "world/map.h"
#include "world/mapgrid.h"
#include "save/save.h"
#include "save/saveget.h"
#include "render/sprite.h"
#include "sim/unitmisc.h"

#include "core/dk_globals.h"
#include "render/sortdisp.h"

#include <bit>
#include <cstring>

namespace dk {
namespace {

inline auto& ovl_grid_rows() noexcept { return ::dk::g_mapgrid_rows; }
inline auto& ovl_grid_width() noexcept { return ::dk::g_mapgrid_width; }
inline auto& ovl_grid_height() noexcept { return ::dk::g_mapgrid_height; }
inline int& ovl_view_x() noexcept { return ::dk::view_pixel_origin.x; }
inline int& ovl_view_y() noexcept { return ::dk::view_pixel_origin.y; }
inline auto& ovl_menu_clip() noexcept { return ::dk::map_clip_rectangle; }
inline const char*& ovl_error_file() noexcept { return ::dk::g_error_file; }
inline int& ovl_error_line() noexcept { return ::dk::g_error_line; }
inline int& ovl_viewing_team() noexcept { return ::dk::g_viewing_team; }
inline auto& ovl_preserve_heights() noexcept { return ::dk::g_editing_flags; }

using Element = DISPLAY_ELEMENT;

OverlayAnimationClock overlay_animation_clock;


void assert_native(bool condition, int line, const char* file, const char* expression) {
    if (!condition) ::dk::Debug_Assert(line, file, expression);
}

template<class Arg>
void report_error(int line, const char* file, const char* format, Arg arg) {
    ovl_error_file() = file;
    ovl_error_line() = line;
    ::dk::_error(4, format, arg);
}

int add(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) + std::uint32_t(b)); }
int sub(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) - std::uint32_t(b)); }
int mul(int a, int b) { return std::bit_cast<int>(std::uint32_t(a) * std::uint32_t(b)); }
int fixed_frame(int frame) { return mul(frame, 0x10000); }

void release_overlay(OVERLAY* overlay) {
    assert_native(overlay != nullptr, 0x47, original_data::str_005E8164, original_data::str_005E815C);
    assert_native(overlay_head() != nullptr, 0x48, original_data::str_005E8190, original_data::str_005E8184);
    ::dk::Mapgrid_RemoveOverlay(overlay);
    if (overlay->type >= 0) {
        auto& instances = overlay_types()[overlay->type].instances;
        instances = sub(instances, 1);
    }
    ::dk::Sortdisp_DeleteElement(overlay->element);
    if (overlay->secondary_element) ::dk::Sortdisp_DeleteElement(overlay->secondary_element);
    if (overlay->next) overlay->next->previous = overlay->previous;
    if (overlay->previous) {
        overlay->previous->next = overlay->next;
    } else {
        overlay_head() = overlay_head()->next;
    }
    void* allocation = overlay;
    dk_free(&allocation);
}

void delete_all_overlays() {
    overlay_animation_clock.reset();
    while (overlay_head()) release_overlay(overlay_head());
}

void delete_all_types() {
    overlay_animation_clock.reset();
    foliage::clear_cache();
    for (int i = 0; i < overlay_type_count(); ++i) {
        auto& type = overlay_types()[i];
        if (type.menu_image.pixels) ::dk::Graph_BmpDispose(&type.menu_image);
        ::dk::Healthexpl_FreeList(reinterpret_cast<dk::HEALTH_EXPLOSION**>(&type.health_explosions));
    }
    overlay_type_count() = 0;
    for (auto& crater : crater_types) crater = nullptr;
}

void update_display_frame(OVERLAY* overlay, int frame) {
    assert_native(overlay != nullptr, 0x1CE, original_data::str_005E827C, original_data::str_005E8278);
    assert_native(overlay->element != nullptr, 0x1CF, original_data::str_005E82AC, original_data::str_005E829C);
    if (!overlay->pending_delete && !overlay->hidden) ::dk::Sortdisp_UpdateFrame(overlay->element, frame);
}

void set_frame(OVERLAY* overlay, int frame) {
    assert_native(overlay != nullptr, 0x11E, original_data::str_005E8234, original_data::str_005E8230);
    const int type = overlay->type;
    overlay->frame = frame;
    if (type == -1) update_display_frame(overlay, frame);
}

void make_visible(OVERLAY* overlay) {
    ::dk::Sortdisp_TurnOn(overlay->element);
    update_display_frame(overlay, overlay->frame);
    if (overlay->secondary_element) {
        ::dk::Sortdisp_TurnOn(overlay->secondary_element);
        // The inlined second refresh still addresses the PRIMARY element.
        update_display_frame(overlay, overlay->frame);
    }
}

void update_fog(OVERLAY* overlay) {
    int left{}, top{}, right{}, bottom{};
    ::dk::Sortdisp_GetExtent(
        overlay->element, &left, &top, &right, &bottom);
    const int visible = ::dk::Fog_VisiblePixelRect(
        left, top, right, bottom, ovl_viewing_team());
    if (visible && overlay->pending_delete) {
        release_overlay(overlay);
        return;
    }
    overlay->hidden = !visible;
    if (!overlay->hidden) make_visible(overlay);
}

OVERLAY* find_at_pixel(int x, int y) {
    OVERLAY* found = nullptr;
    ::dk::Mapgrid_IterateOverlaysInPixelRect(
        &::dk::Ovl_IsThingHere, &found, x, y, add(x, 1), add(y, 1));
    return found;
}

void move_to(OVERLAY* overlay, int x, int y) {
    ::dk::Mapgrid_RemoveOverlay(overlay);
    overlay->tile_x = x;
    overlay->tile_y = y;
    overlay->x = mul(x, 24);
    overlay->y = mul(y, 24);
    ::dk::Sortdisp_UpdateXY(overlay->element, overlay->x, overlay->y);
    if (overlay->secondary_element) {
        ::dk::Sortdisp_UpdateXY(overlay->secondary_element, overlay->x, overlay->y);
    }
    ::dk::Mapgrid_PutOverlay(overlay);
}

} // namespace

void Ovl_DeleteAllOverlayTypes() {
    delete_all_types();
}

void Ovl_Delete(OVERLAY* overlay) {
    if (overlay->hidden) {
        overlay->pending_delete = 1;
    } else {
        release_overlay(overlay);
    }
}

void Ovl_DeleteAllOverlays() {
    delete_all_overlays();
}

void Ovl_Close() {
    delete_all_overlays();
    delete_all_types();
}

void Ovl_InitType(OVERLAY_TYPE* type, int index) {
    // Definitions can also be replaced in place without changing overlay_type_count().
    foliage::invalidate_cache();
    *type = {};
    type->index = index;
    type->menu_image.flags = 1;
}

OVERLAY_TYPE* Ovl_NewType() {
    assert_native(overlay_type_count() < 150, 0xA7, original_data::str_005E81D0, original_data::str_005E81B0);
    const int index = overlay_type_count();
    auto* type = &overlay_types()[index];
    Ovl_InitType(type, index);
    overlay_type_count() = add(overlay_type_count(), 1);
    return type;
}

void Ovl_FreeType(OVERLAY_TYPE* type) {
    // 475360 is a tail jump to Graph_BmpDispose with ECX = &menu_image.
    if (type->menu_image.pixels) ::dk::Graph_BmpDispose(&type->menu_image);
}

int Ovl_NrTypes() {
    return overlay_type_count();
}

int Ovl_FindType(const char* name) {
    const auto compare = &::_stricmp;
    for (int i = 0; i < overlay_type_count(); ++i) {
        if (compare(overlay_types()[i].lookup_name, name) == 0) return i;
    }
    return -1;
}

void Ovl_Display(OVERLAY* overlay) {
    const int x = sub(overlay->x, ovl_view_x());
    const int y = sub(overlay->y, ovl_view_y());
    if (add(x, overlay->x_extent) <= 0 || x >= Map_ViewPixelXSize() || y <= 0 ||
        sub(y, overlay->y_extent) >= Map_ViewPixelYSize() || overlay->hidden) {
        return;
    }
    if (overlay->type == -1) {
        ::dk::Sortdisp_UpdateFrame(overlay->element, overlay->frame);
        return;
    }
    if (!overlay->animation.finished) {
        Sortdisp_UpdateSprite(overlay->element, overlay->animation.sprite);
        ::dk::Sortdisp_UpdateFrame(overlay->element, overlay->animation.display_frame);
    }
    if (!overlay->secondary_animation.finished && overlay->secondary_element) {
        Sortdisp_UpdateSprite(overlay->secondary_element, overlay->secondary_animation.sprite);
        ::dk::Sortdisp_UpdateFrame(overlay->secondary_element, overlay->secondary_animation.display_frame);
    }
}

void Ovl_PutOverlayTypeMenuImage(int type, int x, int y, int) {
    assert_native(type >= 0 && type < overlay_type_count(), 0x106, original_data::str_005E8210, original_data::str_005E81F0);
    auto& image = overlay_types()[type].menu_image;
    const int width = image.width;
    const int height = image.height;
    auto* backbuffer = ::dk::Backbuf_GetBackbuffer();
    ::dk::Graph_BmpOverlay(
        backbuffer, ovl_menu_clip(), nullptr, x, y, &image, 0, 0, width, height);
}

void Ovl_SetRenderType(OVERLAY* overlay, int render_type, int team) {
    ::dk::Sortdisp_UpdateRenderType(overlay->element, render_type);
    ::dk::Sortdisp_UpdateTeam(overlay->element, team);
}

void Ovl_SetFrame(OVERLAY* overlay, int frame) {
    set_frame(overlay, frame);
}

int Ovl_GetFrame(OVERLAY* overlay) {
    assert_native(overlay != nullptr, 0x12C, original_data::str_005E8258, original_data::str_005E8254);
    return overlay->frame;
}

void Ovl_MakeVisible(OVERLAY* overlay) {
    make_visible(overlay);
}

void Ovl_UpdateFogOne(OVERLAY* overlay) {
    update_fog(overlay);
}

void Ovl_UpdateOverlayAndMiniBuildingVisibility() {
    const int budget = mul(ovl_grid_width(), ovl_grid_height()) / 8;
    for (int i = 0; i < (budget > 1 ? budget : 1); ++i) {
        int x{}, y{};
        if (!::dk::Mapgrid_GetNextFogChangedGrid(&x, &y, ovl_viewing_team())) break;
        for (auto* overlay = ovl_grid_rows()[y][x].overlay_head; overlay;) {
            auto* next = overlay->grid_next;
            update_fog(overlay);
            overlay = next;
        }
        for (auto* building = ovl_grid_rows()[y][x].mini_building_head; building;) {
            // The grid link is also accessed at +0x0C by Mapgrid_PutMiniBuilding.
            auto* next = building->grid_next;
            ::dk::Build_UpdateMiniBuilding(building);
            building = next;
        }
    }
}

void Ovl_MakeAllOverlaysVisible() {
    for (int y = 0; y < ovl_grid_height(); ++y) {
        for (int x = 0; x < ovl_grid_width(); ++x) {
            for (auto* overlay = ovl_grid_rows()[y][x].overlay_head; overlay;) {
                auto* next = overlay->grid_next;
                if (overlay->type >= 0) make_visible(overlay);
                overlay = next;
            }
        }
    }
}

void Ovl_ProcessOverlaysOnScreen() {
    const bool paused = ::dk::g_video_state == 4 || ::dk::tactics_run_options.paused;
    bool advance = overlay_animation_clock.advance(::dk::Timer_get_ms(), paused);
    const int x = ovl_view_x();
    const int y = ovl_view_y();
    ::dk::Mapgrid_IterateOverlaysInPixelRect(
        &::dk::Ovl_ProcessOverlay, &advance, x, y,
        add(x, Map_ViewPixelXSize() + 24), add(y, Map_ViewPixelYSize() + 24));
}

void Ovl_ProcessOverlay(OVERLAY* overlay, void* context) {
    const bool advance = !context || *static_cast<const bool*>(context);
    if (advance && !overlay->pending_delete && overlay->type != -1) {
        const auto update = &::dk::Anim_IteratorUpdate;
        update(&overlay->animation);
        if (overlay_types()[overlay->type].secondary_animation) update(&overlay->secondary_animation);
    }
    Ovl_Display(overlay);
}

void Ovl_UpdateDisplayFrame(OVERLAY* overlay, int frame) {
    update_display_frame(overlay, frame);
}

int Ovl_UpdateAnimation(OVERLAY* overlay) {
    assert_native(overlay != nullptr, 0x1DC, original_data::str_005E82D0, original_data::str_005E82CC);
    assert_native(overlay->element != nullptr, 0x1DD, original_data::str_005E8300, original_data::str_005E82F0);
    SPRITE_SECTION section{};
    ::dk::Sprite_SectionInfo(overlay->element->sprite, overlay->static_section, &section);
    auto& position = overlay->animation.frame;
    const int rate = overlay->animation.step;
    switch (overlay->static_mode) {
    case 0:
        return 1;
    case 1: {
        position = add(position, rate);
        const int limit = fixed_frame(add(section.y, 1));
        if (position >= limit) {
            position = add(position, fixed_frame(sub(sub(section.x, section.y), 1)));
            if (position >= limit) position = fixed_frame(section.x);
        }
        break;
    }
    case 2:
        position = add(position, rate);
        if (position >= fixed_frame(add(section.y, 1))) return 1;
        break;
    case 3:
        position = sub(position, rate);
        if (position < fixed_frame(section.x)) return 1;
        break;
    }
    set_frame(overlay, position >> 16);
    return 0;
}

void Ovl_PlayAnimation(OVERLAY* overlay, int section, int mode) {
    assert_native(overlay != nullptr, 0x215, original_data::str_005E8324, original_data::str_005E8320);
    assert_native(overlay->element != nullptr, 0x216, original_data::str_005E8354, original_data::str_005E8344);
    if (overlay->type != -1) {
        report_error(0x22D, original_data::str_005E8374, original_data::str_005E8394, overlay_types()[overlay->type].name);
        return;
    }
    const int old_section = overlay->static_section;
    overlay->static_mode = mode;
    if (old_section != section) {
        SPRITE_SECTION info{};
        ::dk::Sprite_SectionInfo(overlay->element->sprite, section, &info);
        overlay->static_section = section;
        overlay->animation.step = info.scale;
        overlay->animation.frame = fixed_frame(info.x);
        set_frame(overlay, overlay->animation.frame >> 16);
    }
}

OVERLAY* Ovl_NewAtPixelPos(int type, int id, int team, int level, SPRITE* sprite,
                                    int width, int height, int x, int y) {
    auto* overlay = static_cast<OVERLAY*>(dk_malloc(sizeof(OVERLAY)));
    assert_native(overlay != nullptr, 0x241, original_data::str_005E83BC, original_data::str_005E83B8);
    *overlay = {};
    if (type != -1) {
        auto& instances = overlay_types()[type].instances;
        instances = add(instances, 1);
    }
    overlay->x = x;
    overlay->y = y;
    overlay->element = ::dk::Sortdisp_AddElement(sprite, 0, team, 0, 0, x, y, level, 0);
    overlay->secondary_element = nullptr;
    ::dk::Sortdisp_TurnOff(overlay->element);
    overlay->type = type;
    overlay->owner_id = id;
    overlay->team_color = team;
    overlay->x_extent = width;
    overlay->y_extent = height;
    overlay->hidden = 1;
    overlay->pending_delete = 0;
    overlay->grid_next = nullptr;
    overlay->grid_previous = nullptr;
    overlay->reserved_overlay_state = 0;
    overlay->health = 0;
    overlay->frame = 0;
    const auto setup = &::dk::Anim_SetupAnimIterator;
    setup(&overlay->animation);
    setup(&overlay->secondary_animation);
    overlay->tile_x = x / 24;
    overlay->tile_y = y / 24;
    if (type >= 0) {
        const auto& definition = overlay_types()[type];
        overlay->health = definition.initial_health;
        const auto start = &::dk::Anim_IteratorStart;
        start(&overlay->animation, definition.animation);
        if (definition.secondary_animation) {
            start(&overlay->secondary_animation, definition.secondary_animation);
            overlay->secondary_element = ::dk::Sortdisp_AddElement(
                overlay->secondary_animation.sprite, 0, team, 0, 0, x, y, 1, 0);
            ::dk::Sortdisp_TurnOff(overlay->secondary_element);
            ::dk::Sortdisp_UpdateRenderType(overlay->secondary_element, 2);
            ::dk::Sortdisp_UpdateTeam(overlay->secondary_element, 0x30);
        }
    } else {
        SPRITE_SECTION section{};
        ::dk::Sprite_SectionInfo(overlay->element->sprite, 0, &section);
        overlay->animation.step = section.scale;
        overlay->animation.frame = fixed_frame(section.x);
    }
    overlay->next = overlay_head();
    overlay->previous = nullptr;
    if (overlay_head()) overlay_head()->previous = overlay;
    overlay_head() = overlay;
    ::dk::Mapgrid_PutOverlay(overlay);
    update_fog(overlay);
    return overlay;
}

OVERLAY* Ovl_New(int type, int id, int team, int level, SPRITE* sprite,
                          int width, int height, int x, int y) {
    return Ovl_NewAtPixelPos(type, id, team, level, sprite, width, height, mul(x, 24), mul(y, 24));
}

namespace {

void write_height(MAPCELL& cell, int height) {
    cell.height_word = static_cast<std::uint16_t>((cell.height_word & ~0x1F) | height);
}

int clamp_height(int height) {
    return height < 0 ? 0 : (height > 16 ? 16 : height);
}

int apply_effects(const char* name, int x, int y, bool no_overwrite) {
    int height = 0;
    if (::dk::Map_ValidLocation(x, y)) {
        height = ::dk::Line_GetElement(x, y, no_overwrite ? original_data::str_005E8480 : original_data::str_005E83DC,
                                       no_overwrite ? 0x2FD : 0x2B9)->height_word & 0x1F;
    }
    auto* effect = ::dk::Effects_FindOvlEffect(name);
    if (effect) {
        int highest = no_overwrite ? -1 : 0;
        auto* data = static_cast<const std::uint8_t*>(effect->cells);
        for (int dy = 0; dy < effect->height; ++dy) {
            const int ty = add(y, dy);
            for (int dx = 0; dx < effect->width; ++dx) {
                const int tx = add(x, dx);
                if (!::dk::Map_ValidLocation(tx, ty)) continue;
                const auto* file = no_overwrite ? original_data::str_005E84A0 : original_data::str_005E83FC;
                auto* cell = ::dk::Line_GetElement(tx, ty, file, no_overwrite ? 0x308 : 0x2C5);
                // Clipped cells do not consume bytes from the native stream.
                const int terrain = std::bit_cast<std::int8_t>(*data++);
                const int delta = std::bit_cast<std::int8_t>(*data++);
                const int old_height = cell->height_word & 0x1F;
                if (delta) height = old_height;
                const int new_height = clamp_height(old_height + delta);
                if (!ovl_preserve_heights()) write_height(*cell, new_height);
                if (terrain != 0x1F && (!no_overwrite || (cell->height_word & 0x3E0) == 0x3E0)) {
                    ::dk::Map_SetEffects(tx, ty, static_cast<std::uint32_t>(terrain));
                    if (highest <= new_height) highest = new_height;
                }
            }
        }
        if (highest != -1 && !ovl_preserve_heights()) {
            for (int dy = 0; dy < effect->height; ++dy) {
                const int ty = add(y, dy);
                for (int dx = 0; dx < effect->width; ++dx) {
                    const int tx = add(x, dx);
                    if (!::dk::Map_ValidLocation(tx, ty)) continue;
                    const auto* file = no_overwrite ? original_data::str_005E84C0 : original_data::str_005E841C;
                    auto* cell = ::dk::Line_GetElement(tx, ty, file, no_overwrite ? 0x324 : 0x2E1);
                    const auto tile = ::dk::Map_TileId(tx, ty);
                    if (!(tile & 0x000FU) || !(tile & 0x00F0U) ||
                        !(tile & 0x0F00U) || !(tile & 0xF000U)) {
                        write_height(*cell, highest);
                    }
                }
            }
        }
    } else {
        report_error(no_overwrite ? 0x330 : 0x2EC, no_overwrite ? original_data::str_005E84E0 : original_data::str_005E843C,
                     no_overwrite ? original_data::str_005E8500 : original_data::str_005E845C, name);
    }
    ::dk::Build_MaybeUnFogAll();
    return height;
}

OVERLAY_EFFECT* effect_for_overlay(const OVERLAY& overlay) {
    auto* effect = ::dk::Effects_FindOvlEffect(overlay_types()[overlay.type].name);
    if (!effect) report_error(0x419, original_data::str_005E85C8, original_data::str_005E85E8, overlay_types()[overlay.type].name);
    return effect;
}

void create_crater(int x, int y, int size) {
    const auto* type = crater_types[size - 1];
    if (!type) report_error(0x3EC, original_data::str_005E8588, original_data::str_005E85A8, size);
    const int id = ::dk::Id_New();
    auto* overlay = Ovl_NewAtPixelPos(type->index, id, -1, type->display_layer, type->sprite,
                                      type->x_extent, type->y_extent, mul(x, 24), mul(y, 24));
    const auto* effect = effect_for_overlay(*overlay);
    Ovl_GetEffectsNoOverwrite(type->name, sub(overlay->tile_x, effect->width / 2),
                              sub(overlay->tile_y, effect->height / 2));
}

} // namespace

int Ovl_GetEffects(const char* name, int x, int y) {
    return apply_effects(name, x, y, false);
}

int Ovl_GetEffectsNoOverwrite(const char* name, int x, int y) {
    return apply_effects(name, x, y, true);
}

void Ovl_ReplaceEffects(const char* name, int x, int y) {
    auto* effect = ::dk::Effects_FindOvlEffect(name);
    if (!effect) {
        report_error(0x35E, original_data::str_005E8544, original_data::str_005E8564, name);
        return;
    }
    auto* data = static_cast<const std::uint8_t*>(effect->cells);
    for (int dy = 0; dy < effect->height; ++dy) {
        const int ty = add(y, dy);
        for (int dx = 0; dx < effect->width; ++dx) {
            const int tx = add(x, dx);
            if (!::dk::Map_ValidLocation(tx, ty)) continue;
            auto* cell = ::dk::Line_GetElement(tx, ty, original_data::str_005E8524, 0x34B);
            if (*data++ != 0x1F) ::dk::Map_SetEffects(tx, ty, 0x1F);
            // This path zero-extends the delta, unlike the two apply paths.
            const int height = (cell->height_word & 0x1F) - *data++;
            if (!ovl_preserve_heights()) write_height(*cell, clamp_height(height));
        }
    }
}

OVERLAY* Ovl_IsThing(int x, int y) {
    return find_at_pixel(add(x, ovl_view_x()), sub(add(y, ovl_view_y()), 32));
}

void Ovl_IsThingHere(OVERLAY* overlay, void* context) {
    if (!overlay->pending_delete && overlay->owner_id != -1) *static_cast<OVERLAY**>(context) = overlay;
}

OVERLAY* Ovl_IsThingAbsolute(int x, int y) {
    return find_at_pixel(x, y);
}

void Ovl_DoDamage(OVERLAY* overlay, int damage) {
    if (overlay->type < 0) return;
    const auto& type = overlay_types()[overlay->type];
    const int maximum = type.initial_health;
    if (maximum == 0) return;
    const int old_health = overlay->health;
    const int before = mul(old_health, 100) / maximum;
    const int new_health = sub(old_health, damage);
    overlay->health = new_health;
    const int after = mul(new_health, 100) / maximum;
    for (auto* crossing = ::dk::Healthexpl_FindFirstCrossing(before, after, reinterpret_cast<dk::HEALTH_EXPLOSION*>(type.health_explosions));
         crossing;
         crossing = ::dk::Healthexpl_FindNextCrossing(before, after, crossing)) {
        auto* element = overlay->element;
        auto* handle = &overlay->explosion;
        if (::dk::Expl_ValidExpl(handle)) {
            ::dk::Expl_TerminateExpl(handle);
        }
        int x{}, y{};
        ::dk::Sortdisp_GetXY(element, &x, &y);
        const int frame = ::dk::Sortdisp_GetFrame(element);
        auto* sprite = Sortdisp_GetSprite(element);
        ::dk::Expl_MakeExplosion(
            handle, crossing->type, nullptr, 0, frame, 0, x, y, sprite);
    }
    if (overlay->health > 0) return;
    const auto& dead_type = overlay_types()[overlay->type];
    const int crater = static_cast<int>((dead_type.flags & 0x7F8U) >> 3U);
    if (crater > 0 && crater < 150) create_crater(overlay->tile_x, overlay->tile_y, crater);

    const auto* effect = effect_for_overlay(*overlay);
    Ovl_ReplaceEffects(dead_type.name, sub(overlay->tile_x, effect->width / 2),
                       sub(overlay->tile_y, effect->height / 2));
    if (overlay->hidden) {
        overlay->pending_delete = 1;
    } else {
        release_overlay(overlay);
    }
}

int Ovl_CreateCraterAt(int x, int y, int size) {
    if (size <= 0 || size >= 150) return 0;
    create_crater(x, y, size);
    return 1;
}

void Ovl_DisplayAll() {
    for (auto* overlay = overlay_head(); overlay; overlay = overlay->next) {
        ::dk::Sortdisp_TurnOn(overlay->element);
        if (overlay->secondary_element) ::dk::Sortdisp_TurnOn(overlay->secondary_element);
        overlay->hidden = 0;
    }
}

void Ovl_GetEffectsPos(OVERLAY* overlay, int* x, int* y) {
    const auto* effect = effect_for_overlay(*overlay);
    *x = sub(overlay->tile_x, effect->width / 2);
    *y = sub(overlay->tile_y, effect->height / 2);
}

void Ovl_GetEffectsPosAt(const char* name, int x, int y, int* left, int* top) {
    const auto* effect = ::dk::Effects_FindOvlEffect(name);
    if (!effect) report_error(0x425, original_data::str_005E85FC, original_data::str_005E861C, name);
    *left = sub(x, effect->width / 2);
    *top = sub(y, effect->height / 2);
}

void Save_GetOvls() {
    const auto save_block = &::dk::Save_Block_;
    for (auto& type : overlay_types()) save_block(3, &type, 0x13, sizeof(type));
    save_block(1, &overlay_head(), overlay_root_save_tag, sizeof(OVERLAY*));
    for (auto* overlay = overlay_head(); overlay; overlay = overlay->next) {
        save_block(0, overlay, 0x12, sizeof(*overlay));
    }
}

void Ovl_AllOn() {
    for (auto* overlay = overlay_head(); overlay; overlay = overlay->next) ::dk::Mapgrid_PutOverlay(overlay);
}

void Ovl_AllOff() {
    for (auto* overlay = overlay_head(); overlay; overlay = overlay->next) ::dk::Mapgrid_RemoveOverlay(overlay);
}

void Ovl_UnHilite(OVERLAY* overlay, int render_type) {
    ::dk::Sortdisp_UpdateTeam(overlay->element, overlay->team_color);
    ::dk::Sortdisp_UpdateRenderType(overlay->element, render_type);
}

int Ovl_Hilite(OVERLAY* overlay) {
    const int old = ::dk::Sortdisp_GetRenderType(overlay->element);
    ::dk::Sortdisp_UpdateTeam(overlay->element, 0x10);
    ::dk::Sortdisp_UpdateRenderType(overlay->element, 8);
    return old;
}

void Ovl_MoveTo(OVERLAY* overlay, int x, int y) {
    if (overlay) move_to(overlay, x, y);
}

void Ovl_MoveRel(OVERLAY* overlay, int dx, int dy) {
    if (overlay) move_to(overlay, add(overlay->tile_x, dx), add(overlay->tile_y, dy));
}

void Ovl_RotateAll(OVERLAY* first) {
    for (auto* overlay = first; overlay; overlay = overlay->next) {
        if (overlay->owner_id != -1) {
            move_to(overlay, sub(sub(map_width(), overlay->tile_x), 1),
                    sub(sub(map_height(), overlay->tile_y), 1));
        }
    }
}

int Ovl_CanBuildHere(const char* name, int x, int y, std::uint8_t* status, int ignore_effects) {
    const auto* effect = ::dk::Effects_FindOvlEffect(name);
    if (!effect) report_error(0x4BF, original_data::str_005E8630, original_data::str_005E8650, name);
    auto* data = static_cast<const std::uint8_t*>(effect->cells);
    bool available = true;
    bool outside = false;
    for (int ty = y; ty < add(y, effect->height); ++ty) {
        for (int tx = x; tx < add(x, effect->width); ++tx) {
            if (!status && !available) return 0;
            const int terrain = *data;
            data += 2;
            // The first out-of-bounds cell marks the remainder of this scan.
            if (!outside) outside = tx <= 0 || ty <= 0 || tx >= map_width() || ty >= map_height();
            std::uint8_t reason;
            if (terrain == 0x1F) {
                reason = 0;
            } else if (outside) {
                reason = 2;
            } else if (!ignore_effects &&
                       (::dk::Line_GetElement(tx, ty, original_data::str_005E8664, 0x4FE)->height_word & 0x3E0) != 0x3E0) {
                available = false;
                reason = 8;
            } else if (::dk::Units_UnitAtMapLevel(1, tx, ty)) {
                available = false;
                reason = 6;
            } else {
                reason = 1;
            }
            if (status) status[sub(tx, x) + mul(sub(ty, y), effect->width)] = reason;
        }
    }
    return available && !outside;
}

} // namespace dk
