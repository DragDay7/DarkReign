#include "render/sprite.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstring>
#include "core/debug.h"
#include "core/error.h"
#include "save/save.h"
#include "core/tlog.h"

#include "io/packman.h"
#include "core/str.h"

#include <algorithm>
#include <bit>
#include <type_traits>

namespace dk {
namespace {

int max_y_size_storage{};
inline auto& max_y_size() noexcept { return max_y_size_storage; }
SPRITE* sprite_head_storage{};
inline auto& sprite_head() noexcept { return sprite_head_storage; }
std::uint32_t sprite_bytes_storage{};
inline auto& sprite_bytes() noexcept { return sprite_bytes_storage; }
std::int32_t high_water_storage{};
inline auto& high_water() noexcept { return high_water_storage; }
int sprite_state_storage{};
inline auto& sprite_state() noexcept { return sprite_state_storage; }
const std::int32_t* primary_pack_storage{};
inline auto& primary_pack() noexcept { return primary_pack_storage; }
const std::int32_t* alternate_pack_storage{};
inline auto& alternate_pack() noexcept { return alternate_pack_storage; }
inline int& use_alternate() noexcept { return ::dk::g_active_expansion_rules; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }



void assert_sprite(bool valid, int line, const char* file, const char* condition) {
    if (valid) return;
    ::dk::Debug_Assert(
        line, file, condition);
}

template<class T>
void free_data(T*& data) {
    if (data) dk_free(reinterpret_cast<void**>(&data));
}

void free_header(SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x157, original_data::str_005CF124, original_data::str_005CF11C);
    if (sprite->previous) sprite->previous->next = sprite->next;
    if (sprite->next) sprite->next->previous = sprite->previous;
    if (sprite == sprite_head()) sprite_head() = sprite->next;
    dk_free(reinterpret_cast<void**>(&sprite));
}

void free_sprite_data(SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x167, original_data::str_005CF150, original_data::str_005CF148);
    sprite_bytes() -= sprite->allocated_bytes;
    free_data(sprite->image_indices);
    free_data(sprite->section_data);
    free_data(sprite->frame_geometry);
    free_data(sprite->image_data);
    free_data(sprite->pixels);
    free_data(sprite->hotspot_data);
}

void free_sprite(SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x178, original_data::str_005CF17C, original_data::str_005CF174);
    sprite->references = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(sprite->references) - 1U);
    if (sprite->references > 0) return;
    free_sprite_data(sprite);
    free_header(sprite);
}

void reset_sprites() {
    while (auto* sprite = sprite_head()) {
        auto* next = sprite->next;
        trace_file() = original_data::str_005CEB9C;
        trace_line() = 0x4B;
        ::dk::tlog(
            2, "%p Freeing sprite %s(%d), next is %s", static_cast<void*>(sprite), sprite->name,
            sprite->references, next ? next->name : original_data::str_005CEBC0);
        sprite_head()->references = 1;
        free_sprite(sprite_head());
        sprite_head() = next;
    }
    high_water() = 0;
    sprite_bytes() = 0;
    sprite_state() = 0;
    max_y_size() = 0;
    primary_pack() = nullptr;
    alternate_pack() = nullptr;
}

struct SpriteError {
    int line;
    const char* file;
    const char* message;

    void report(int level, const char* path) const {
        error_file() = file;
        error_line() = line;
        ::dk::_error(level, message, path);
    }
};

void section_info(const SPRITE* sprite, int index, SPRITE_SECTION* section) {
    assert_sprite(sprite != nullptr, 0x1B0, original_data::str_005CF2B0, original_data::str_005CF2A8);
    assert_sprite(section != nullptr, 0x1B1, original_data::str_005CF2E0, original_data::str_005CF2D4);
    *section = index >= 0 && index < sprite->sections ? sprite->section_data[index] : SPRITE_SECTION{0, 0, 65536, 0};
}

bool same_geometry(const SPRITE* first, const SPRITE* second) {
    if (first->frames != second->frames || first->rotations != second->rotations ||
        first->hotspots != second->hotspots || first->sections != second->sections) return false;
    for (int i = 0; i < first->frames; ++i) {
        if (first->frame_geometry[i] != second->frame_geometry[i]) return false;
    }
    return true;
}

} // namespace

void Sprite_Init() {
    reset_sprites();
}

void Sprite_Done() {
    reset_sprites();
}

void Sprite_SetPackClass(const std::int32_t* primary, const std::int32_t* alternate) {
    assert_sprite(primary != nullptr, 0x62, original_data::str_005CEC0C, original_data::str_005CEBF8);
    assert_sprite(alternate != nullptr, 0x63, original_data::str_005CEC44, original_data::str_005CEC30);
    primary_pack() = primary;
    alternate_pack() = alternate;
}

SPRITE* Sprite_Load(const char* path, int, int) {
    auto* file = use_alternate() ? PackMan_OpenFile(path, alternate_pack()) : nullptr;
    const bool alternate = file != nullptr;
    if (!file) file = PackMan_OpenFile(path, primary_pack());
    if (!file) return nullptr;

    char key[260];
    strmcpy(key, PackMan_GetPackFileName(file), sizeof(key));
    strmcat(key, original_data::str_005CEC68, sizeof(key));
    strmcat(key, path, sizeof(key));
    for (auto* sprite = sprite_head(); sprite; sprite = sprite->next) {
        if (!::_stricmp(key, sprite->name)) {
            PackMan_CloseFile(file);
            sprite->references = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(sprite->references) + 1U);
            return sprite;
        }
    }
    char signature[4];
    if (PackMan_ReadFile(signature, sizeof(signature), file) != sizeof(signature)) {
        SpriteError{0xA1, original_data::str_005CEC6C, original_data::str_005CEC90}.report(4, path);
    }
    int caps = -1;
    if (!std::strncmp(signature, original_data::str_005CECAC, sizeof(signature))) caps = 0;
    else if (!std::strncmp(signature, original_data::str_005CECB4, sizeof(signature))) caps = 1;
    else if (!std::strncmp(signature, original_data::str_005CECBC, sizeof(signature))) caps = 2;
    if (caps == -1) SpriteError{0xB6, original_data::str_005CECC4, original_data::str_005CECE8}.report(4, path);
    // The native loader does not test the read length for these scalar fields.
    std::int32_t version;
    PackMan_ReadFile(&version, 4, file);
    if (version != 0x210) {
        SpriteError{0x149, original_data::str_005CF0CC, original_data::str_005CF0F0}.report(4, path);
        PackMan_CloseFile(file);
        return nullptr;
    }
    auto* sprite = static_cast<SPRITE*>(dk_malloc(sizeof(SPRITE)));
    if (!sprite) SpriteError{0xC6, original_data::str_005CED04, original_data::str_005CED28}.report(3, path);
    sprite->allocated_bytes = sizeof(SPRITE);
    sprite->caps = caps;
    sprite->alternate_pack = alternate;
    strmcpy(sprite->name, PackMan_GetPackFileName(file), sizeof(sprite->name));
    strmcat(sprite->name, original_data::str_005CED34, sizeof(sprite->name));
    strmcat(sprite->name, path, sizeof(sprite->name));
    sprite->references = 1;
    sprite->next = sprite_head();
    sprite->previous = nullptr;
    if (sprite->next) sprite->next->previous = sprite;
    sprite_head() = sprite;
    PackMan_ReadFile(&sprite->frames, 4, file);
    PackMan_ReadFile(&sprite->rotations, 4, file);
    PackMan_ReadFile(&sprite->width, 4, file);
    PackMan_ReadFile(&sprite->height, 4, file);
    PackMan_ReadFile(&sprite->hotspots, 4, file);
    PackMan_ReadFile(&sprite->sections, 4, file);
    const auto read_data = [&](auto*& out, std::uint32_t count, SpriteError alloc_error, SpriteError read_error) {
        using Element = std::remove_pointer_t<std::remove_reference_t<decltype(out)>>;
        const auto bytes = count * static_cast<std::uint32_t>(sizeof(Element));
        out = static_cast<Element*>(dk_malloc(bytes));
        if (!out) alloc_error.report(3, path);
        sprite->allocated_bytes += bytes;
        if (PackMan_ReadFile(out, bytes, file) != bytes) read_error.report(4, path);
    };
    read_data(sprite->image_indices, static_cast<unsigned>(sprite->frames) * sprite->rotations,
              {0xE6, original_data::str_005CED38, original_data::str_005CED5C}, {0xEB, original_data::str_005CED74, original_data::str_005CED98});
    read_data(sprite->section_data, sprite->sections,
              {0xF2, original_data::str_005CEDB8, original_data::str_005CEDDC}, {0xF7, original_data::str_005CEDF4, original_data::str_005CEE18});
    read_data(sprite->frame_geometry, sprite->frames,
              {0xFE, original_data::str_005CEE38, original_data::str_005CEE5C}, {0x103, original_data::str_005CEE78, original_data::str_005CEE9C});
    read_data(sprite->image_data, sprite->hotspots,
              {0x10A, original_data::str_005CEEC0, original_data::str_005CEEE4}, {0x10F, original_data::str_005CEEFC, original_data::str_005CEF20});
    std::int32_t bytes;
    PackMan_ReadFile(&bytes, 4, file);
    if (bytes <= 0) SpriteError{0x116, original_data::str_005CEF44, original_data::str_005CEF68}.report(4, path);
    read_data(sprite->pixels, bytes, {0x11B, original_data::str_005CEF88, original_data::str_005CEFAC}, {0x120, original_data::str_005CEFC4, original_data::str_005CEFE8});
    std::int32_t hotspot_count;
    PackMan_ReadFile(&hotspot_count, 4, file);
    if (hotspot_count < 0) SpriteError{0x127, original_data::str_005CF008, original_data::str_005CF02C}.report(4, path);
    if (hotspot_count > 0) {
        read_data(sprite->hotspot_data, hotspot_count,
                  {0x12F, original_data::str_005CF050, original_data::str_005CF074}, {0x134, original_data::str_005CF088, original_data::str_005CF0AC});
    } else {
        sprite->hotspot_data = nullptr;
    }
    sprite_bytes() += sprite->allocated_bytes;
    high_water() = std::max(high_water(), std::bit_cast<std::int32_t>(sprite_bytes()));
    max_y_size() = std::max(max_y_size(), sprite->height);
    PackMan_CloseFile(file);
    return sprite;
}

void Sprite_FreeHeader(SPRITE* sprite) {
    free_header(sprite);
}

void Sprite_FreeData(SPRITE* sprite) {
    free_sprite_data(sprite);
}

void Sprite_Free(SPRITE* sprite) {
    free_sprite(sprite);
}

int Sprite_Caps(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x185, original_data::str_005CF1A8, original_data::str_005CF1A0);
    return sprite->caps;
}

int Sprite_Frames(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x18C, original_data::str_005CF1D4, original_data::str_005CF1CC);
    return sprite->frames;
}

int Sprite_Rotations(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x193, original_data::str_005CF200, original_data::str_005CF1F8);
    return sprite->rotations;
}

int Sprite_Sections(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x19A, original_data::str_005CF22C, original_data::str_005CF224);
    return sprite->sections;
}

int Sprite_XSize(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x1A2, original_data::str_005CF258, original_data::str_005CF250);
    return sprite->width;
}

int Sprite_YSize(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x1A9, original_data::str_005CF284, original_data::str_005CF27C);
    return sprite->height;
}

void Sprite_SectionInfo(const SPRITE* sprite, int index, SPRITE_SECTION* section) {
    section_info(sprite, index, section);
}

void Sprite_HotspotInfo(const SPRITE* sprite, int index, int frame, int rotation, SPRITE_HOTSPOT* hotspot) {
    assert_sprite(sprite != nullptr, 0x1C6, original_data::str_005CF30C, original_data::str_005CF304);
    assert_sprite(frame >= 0 && frame < sprite->frames, 0x1C7, original_data::str_005CF34C, original_data::str_005CF330);
    assert_sprite(rotation >= 0 && rotation < sprite->rotations, 0x1C8, original_data::str_005CF38C, original_data::str_005CF370);
    const auto count = sprite->section_data[sprite->frame_geometry[frame]].hotspot_count;
    if (index >= 0 && index < count) {
        const auto image = sprite->image_indices[static_cast<std::uint32_t>(frame) * sprite->rotations + rotation];
        *hotspot = sprite->hotspot_data[sprite->image_data[image].hotspot_offset + index];
    } else {
        *hotspot = {static_cast<std::uint8_t>(sprite->width / 2), static_cast<std::uint8_t>(sprite->height / 2), 1};
    }
}

std::uint8_t* Sprite_Pixmap(const SPRITE* sprite, int frame, int rotation) {
    assert_sprite(sprite != nullptr, 0x1E7, original_data::str_005CF3B8, original_data::str_005CF3B0);
    assert_sprite(frame >= 0 && frame < sprite->frames, 0x1E8, original_data::str_005CF3F8, original_data::str_005CF3DC);
    assert_sprite(rotation >= 0 && rotation < sprite->rotations, 0x1E9, original_data::str_005CF438, original_data::str_005CF41C);
    const auto image = sprite->image_indices[static_cast<std::uint32_t>(frame) * sprite->rotations + rotation];
    return sprite->pixels + sprite->image_data[image].pixel_offset;
}

void Sprite_Section(const SPRITE* sprite, int index, int* x, int* y) {
    SPRITE_SECTION section;
    section_info(sprite, index, &section);
    *x = section.x;
    *y = section.y;
}

int Sprite_Hotspot(const SPRITE* sprite, int index, int frame, int rotation, int* x, int* y) {
    SPRITE_HOTSPOT hotspot;
    Sprite_HotspotInfo(sprite, index, frame, rotation, &hotspot);
    *x = hotspot.x;
    *y = hotspot.y;
    return hotspot.kind;
}

const char* Sprite_Name(const SPRITE* sprite) {
    assert_sprite(sprite != nullptr, 0x207, original_data::str_005CF464, original_data::str_005CF45C);
    return sprite->name;
}

void Save_GetSprites() {
    const auto save = &::dk::Save_Block_;
    for (auto* sprite = sprite_head(); sprite; sprite = sprite->next) save(3, sprite, 0x2D, sizeof(*sprite));
}

int Sprite_MaxYSize() {
    return max_y_size();
}

int Sprite_CompareGeometry(const SPRITE* first, const SPRITE* second) {
    return same_geometry(first, second);
}

int Sprite_CopyFree(SPRITE* dest, SPRITE* source) {
    if (!same_geometry(dest, source) || dest->width != source->width || dest->height != source->height) return 0;
    free_sprite_data(dest);
    strmcpy(dest->name, source->name, sizeof(dest->name));
    dest->frames = source->frames;
    dest->rotations = source->rotations;
    dest->width = source->width;
    dest->height = source->height;
    dest->hotspots = source->hotspots;
    dest->sections = source->sections;
    dest->image_indices = source->image_indices;
    dest->section_data = source->section_data;
    dest->frame_geometry = source->frame_geometry;
    dest->image_data = source->image_data;
    dest->pixels = source->pixels;
    dest->hotspot_data = source->hotspot_data;
    dest->allocated_bytes = source->allocated_bytes;
    free_header(source);
    return 1;
}

} // namespace dk
