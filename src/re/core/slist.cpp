#include "core/slist.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstring>
#ifdef _WIN32
#include <io.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "render/backbuf.h"
#include "core/error.h"
#include "render/font.h"
#include "render/graph.h"
#include "save/save.h"
#include "core/str.h"
#include "core/tlog.h"
#include "core/utils.h"

#include "core/genllist.h"

namespace dk {
namespace {

using Word = std::int32_t;

constexpr Word add(Word a, Word b) {
    return static_cast<Word>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

constexpr Word sub(Word a, Word b) {
    return static_cast<Word>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

constexpr Word mul(Word a, Word b) {
    return static_cast<Word>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

constexpr Word greater(Word a, Word b) {
    return a > b ? a : b;
}

constexpr Word clamp_scroll(Word value, Word limit) {
    return value < 0 ? 0 : value > limit ? limit : value;
}

const char* native_string(const char* va) {
    return va;
}

inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline Word& error_line() noexcept { return reinterpret_cast<Word&>(::dk::g_error_line); }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline Word& log_line() noexcept { return reinterpret_cast<Word&>(::dk::g_trace_line); }

void allocation_error(Word line, const char* file, const char* message) {
    error_file() = native_string(file);
    error_line() = line;
    ::dk::_error(3, native_string(message));
}

void directory_error(Word line, const char* file, const char* message, const char* directory) {
    log_file() = native_string(file);
    log_line() = line;
    ::dk::tlog(2, native_string(message), directory);
}

using MakeFilename = void (*)(char*, const char*, const char*, const char*, const char*,
                                        const char*);

Word box_width(const SList* list) {
    return add(sub(list->right, list->left), 1);
}

Word draw_column_width(const SList* list) {
    if (list->column_width != 0) {
        return list->column_width;
    }
    return list->columns > 1 ? list->measured_width : box_width(list);
}

Word xy_index(const SList* list, Word x, Word y) {
    const auto width = list->columns <= 1 ? box_width(list) : draw_column_width(list);
    const auto row = add(sub(list->scroll_y, list->top), y) / list->row_height;
    const auto column = add(sub(list->scroll_x, list->left), x) / width;
    return add(mul(row, list->columns), column);
}

Word font_width(const SList* list, const char* name) {
    const auto width = &::dk::Font_Width;
    const auto normal = width(name, list->font);
    const auto selected = width(name, list->selected_font);
    return width(name, normal > selected ? list->font : list->selected_font);
}

bool at_entry(const GLL* items) {
    return items->position <= items->count && items->count != 0;
}

SListEntry* entry_at_cursor(SList* list) {
    return static_cast<SListEntry*>(GLL_Get(list->items));
}

void release_entry(SList* list, void* entry) {
    auto* payload = static_cast<SListEntry*>(entry);
    if (list->release) {
        list->release(static_cast<char*>(payload->name), payload->data, payload->value);
    }
    dk_free(&payload->name);
    dk_free(&entry);
}

void clear_other_selections(SList* list, SListEntry* target) {
    if ((list->flags & 1U) == 0) {
        GLL_First(list->items);
        while (at_entry(list->items)) {
            auto* entry = entry_at_cursor(list);
            if (entry != target) {
                entry->selected = 0;
            }
            GLL_Next(list->items);
        }
    }
}

bool dot_name(const char* name) {
    return name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'));
}

bool save_suffix(const char* suffix) {
    return suffix[0] == '.' &&
           (suffix[1] == 's' || suffix[1] == 'S') &&
           (suffix[2] == 'a' || suffix[2] == 'A') &&
           (suffix[3] == 'v' || suffix[3] == 'V');
}

void add_directory_entry(SList* list, _finddata_t& data, char* path) {
    // The binary stores this reused stack buffer as the borrowed data pointer.
    SList_Add(list, -6, data.name, path, 0, 0);
}

} // namespace

SList* SList_Create(Word left, Word top, Word right, Word bottom, std::uint32_t flags,
                              Word row_height, SListDrawCallback draw, SListReleaseCallback release) {
    auto* list = static_cast<SList*>(dk_malloc(sizeof(SList)));
    if (!list) {
        allocation_error(0x23, original_data::str_005D2590, original_data::str_005D25B4);
    }
    list->items = GLL_Create();
    list->left = left;
    list->right = right;
    list->top = top;
    list->bottom = bottom;
    list->row_height = row_height;
    list->draw = draw;
    list->release = release;
    list->flags = flags;
    list->columns = 1;
    list->column_width = 0;
    list->color = 0;
    list->selected_color = 5;
    list->selected_font = 0;
    list->font = 0;
    list->selected_position = 0;
    list->scroll_y = 0;
    list->scroll_x = 0;
    list->selected = nullptr;
    list->measured_width = sub(right, left);
    return list;
}

void SList_Destroy(SList* list) {
    SList_Clear(list);
    GLL_Destroy(list->items, nullptr);
    void* allocation = list;
    dk_free(&allocation);
}

void SList_SetColumns(SList* list, Word columns, Word width) {
    list->columns = columns;
    list->column_width = width;
    list->measured_width = greater(box_width(list) / columns, width);
}

void SList_SetDrawing(SList* list, Word font, Word selected_font, Word color,
                                Word selected_color) {
    list->font = font;
    list->color = color;
    list->selected_color = selected_color;
    list->selected_font = selected_font;
}

Word SList_Add(SList* list, Word index, const char* name, void* data, Word value, Word width) {
    auto* entry = static_cast<SListEntry*>(dk_malloc(sizeof(SListEntry)));
    if (!entry) {
        allocation_error(0x72, original_data::str_005D25BC, original_data::str_005D25E0);
    }
    entry->width = list->draw ? width : font_width(list, name);
    if (entry->width > list->measured_width) {
        list->measured_width = entry->width;
    }
    entry->name = dk_strdup(name);
    entry->data = data;
    entry->value = value;
    entry->selected = 0;

    switch (index) {
    case -6:
    case -5: {
        const auto compare = &::_stricmp;
        GLL_First(list->items);
        while (at_entry(list->items)) {
            const auto* prior = entry_at_cursor(list);
            if ((index == -5 || prior->value <= value) &&
                compare(name, static_cast<const char*>(prior->name)) <= 0) {
                break;
            }
            GLL_Next(list->items);
        }
        GLL_Insert(list->items, entry);
        break;
    }
    case -4:
    case -1:
        if (index == -4) {
            GLL_Last(list->items);
        } else {
            GLL_Goto(list->items, add(list->selected_position, 1));
        }
        if (list->items->position < list->selected_position) {
            list->selected_position = add(list->selected_position, 1);
        }
        GLL_Add(list->items, entry);
        break;
    default:
        if (index == -3) {
            GLL_First(list->items);
        } else {
            GLL_Goto(list->items, add(index == -2 ? list->selected_position : index, 1));
        }
        if (list->items->position <= list->selected_position) {
            list->selected_position = add(list->selected_position, 1);
        }
        GLL_Insert(list->items, entry);
        break;
    }
    return sub(list->items->position, 1);
}

void SList_Clear(SList* list) {
    GLL_First(list->items);
    while (list->items->count != 0) {
        release_entry(list, GLL_Remove(list->items));
    }
    list->selected_position = 0;
    list->scroll_y = 0;
    list->scroll_x = 0;
    list->selected = nullptr;
    list->measured_width = greater(box_width(list) / list->columns, list->column_width);
}

Word SList_ReadDirStructureSave(SList* list, const char* directory) {
    char search_path[260];
    char save_path[260];
    _finddata_t data;
    ::dk::strmcpy(search_path, directory, sizeof(search_path));
    ::dk::strmcat(search_path, native_string(original_data::str_005D25EC), sizeof(search_path));
    GLL_First(list->items);
    const auto search = ::_findfirst(search_path, &data);
    if (search == -1) {
        directory_error(0xFC, original_data::str_005D25F4, original_data::str_005D2618, directory);
        return 0;
    }
    do {
        if (!dot_name(data.name) && (data.attrib & 0x10U) == 0U) {
            char* suffix = data.name;
            while (*suffix != '.' && *suffix != '\0') {
                ++suffix;
            }
            if (save_suffix(suffix)) {
                *suffix = '\0';
                ::dk::Utils_MakeFN(save_path, directory, data.name,
                    native_string(original_data::str_005D264C), native_string(original_data::str_005D2648), native_string(original_data::str_005D2640));
                if (!::dk::Save_IsGameShellOnly(save_path) &&
                    ::dk::Save_IsGameExpansion(save_path)) {
                    add_directory_entry(list, data, search_path);
                }
            }
        }
    } while (::_findnext(search, &data) == 0);
    ::_findclose(search);
    return 1;
}

Word SList_ReadDirStructure(SList* list, const char* directory, std::uint32_t flags) {
    char path[260];
    _finddata_t data;
    ::dk::strmcpy(path, directory, sizeof(path));
    ::dk::strmcat(path, native_string(original_data::str_005D2650), sizeof(path));
    GLL_First(list->items);
    const auto search = ::_findfirst(path, &data);
    if (search == -1) {
        directory_error(0x148, original_data::str_005D2658, original_data::str_005D267C, directory);
        return 0;
    }
    do {
        if (!dot_name(data.name)) {
            const bool is_directory = (data.attrib & 0x10U) != 0U;
            if ((flags & (is_directory ? 1U : 2U)) != 0U) {
                ::dk::Utils_MakeFN(path, directory, data.name,
                    native_string(is_directory ? original_data::str_005D26AC : original_data::str_005D26B8),
                    native_string(is_directory ? original_data::str_005D26A8 : original_data::str_005D26B4),
                    native_string(is_directory ? original_data::str_005D26A4 : original_data::str_005D26B0));
                add_directory_entry(list, data, path);
            }
        }
    } while (::_findnext(search, &data) == 0);
    ::_findclose(search);
    return 1;
}

void SList_Display(SList* list) {
    SListRect clip{list->left, list->top, sub(list->right, list->left), sub(list->bottom, list->top)};
    const auto first_y = sub(clip.y, list->scroll_y % list->row_height);
    const auto rows = add(sub(clip.height, 1) / list->row_height, 2);
    GLL_Goto(list->items, add(mul(list->scroll_y / list->row_height, list->columns), 1));
    const auto font_height = ::dk::Font_Height(list->font);
    Word column = 0;
    for (Word row = 0; row < rows;) {
        const auto y = add(mul(list->row_height, row), first_y);
        const auto offset_x = mul(column, list->column_width != 0 ? list->column_width : list->measured_width);
        const auto width = draw_column_width(list);
        const auto x = add(sub(list->left, list->scroll_x), offset_x);
        if (at_entry(list->items)) {
            auto* entry = entry_at_cursor(list);
            if (list->draw) {
                list->draw(sub(list->items->position, 1), add(sub(list->left, list->scroll_x), offset_x),
                           y, static_cast<char*>(entry->name), entry->data, entry->value, entry->selected, &clip);
            } else {
                const auto color = entry->selected ? list->selected_color : list->color;
                const auto fill_x = add(sub(list->left, list->scroll_x), offset_x);
                const auto height = list->row_height;
                auto* buffer = ::dk::Backbuf_GetBackbuffer();
                ::dk::Graph_BmpFilledBox(buffer, reinterpret_cast<const dk::GRAPH_CLIP_RECT*>(&clip), 0, fill_x, y, width, height, color);
                const auto font = entry->selected ? list->selected_font : list->font;
                ::dk::Font_XPrint(add(sub(list->left, list->scroll_x), offset_x),
                    add(sub(list->row_height, font_height), y), static_cast<const char*>(entry->name),
                    0, font, static_cast<const uint8_t*>(::dk::palette_remaps), reinterpret_cast<const dk::GRAPH_CLIP_RECT*>(&clip), nullptr);
            }
            GLL_Next(list->items);
        } else if (list->draw) {
            list->draw(sub(list->items->position, 1), x, y, nullptr, nullptr, 0, 0, &clip);
        } else {
            const auto height = list->row_height;
            const auto color = list->color;
            auto* buffer = ::dk::Backbuf_GetBackbuffer();
            ::dk::Graph_BmpFilledBox(buffer, reinterpret_cast<const dk::GRAPH_CLIP_RECT*>(&clip), 0, x, y, width, height, color);
        }
        column = add(column, 1);
        if (column >= list->columns) {
            column = 0;
            ++row;
        }
    }
}

Word SList_Scroll(SList* list, Word delta_x, Word delta_y) {
    const auto old_x = list->scroll_x;
    const auto old_y = list->scroll_y;
    const auto rows = sub(add(list->items->count, list->columns), 1) / list->columns;
    const auto max_y = greater(0, sub(add(sub(mul(rows, list->row_height), list->bottom), list->top), 1));
    list->scroll_y = clamp_scroll(add(old_y, delta_y), max_y);
    const auto max_x = greater(0, sub(add(sub(mul(draw_column_width(list), list->columns),
                                              list->right), list->left), 1));
    list->scroll_x = clamp_scroll(add(old_x, delta_x), max_x);
    return list->scroll_x != old_x || list->scroll_y != old_y;
}

Word SList_SelectAtXY(SList* list, Word x, Word y, Word toggle) {
    const auto index = xy_index(list, x, y);
    if (index < 0 || index >= list->items->count) {
        return -1;
    }
    GLL_Goto(list->items, add(index, 1));
    auto* entry = entry_at_cursor(list);
    clear_other_selections(list, entry);
    entry->selected = !toggle || entry->selected == 0;
    if (entry->selected) {
        list->selected = entry;
        list->selected_position = add(index, 1);
    } else {
        list->selected = nullptr;
        list->selected_position = 0;
    }
    return index;
}

char* SList_CurrDisplayName(SList* list) {
    return list->selected ? static_cast<char*>(list->selected->name) : nullptr;
}

Word SList_GetSelected(SList* list, char** name, void** data, Word* value) {
    if (!list->selected) {
        return -1;
    }
    if (name) {
        *name = static_cast<char*>(list->selected->name);
    }
    if (data) {
        *data = list->selected->data;
    }
    if (value) {
        *value = list->selected->value;
    }
    return sub(list->selected_position, 1);
}

Word SList_ChangeSelected(SList* list, const char* name, void* data, Word value, Word width) {
    const auto* old = list->selected;
    if (!old) {
        return 0;
    }
    if (list->release && old->data != data) {
        list->release(static_cast<char*>(old->name), old->data, old->value);
    }
    if (list->selected->name) {
        dk_free(&list->selected->name);
    }
    auto* copied_name = dk_strdup(name);
    list->selected->name = copied_name;
    list->selected->data = data;
    list->selected->value = value;
    if (!list->draw) {
        const auto measure = &::dk::Font_Width;
        const auto* text = static_cast<const char*>(list->selected->name);
        const auto normal = measure(text, list->font);
        const auto selected = measure(text, list->selected_font);
        width = measure(static_cast<const char*>(list->selected->name),
                        normal > selected ? list->font : list->selected_font);
    }
    list->selected->width = width;
    if (width > list->measured_width) {
        list->measured_width = width;
    }
    return 1;
}

Word SList_SetSelectedIndex(SList* list, Word index) {
    list->selected_position = 0;
    list->selected = nullptr;
    GLL_First(list->items);
    Word found = 0;
    while (at_entry(list->items)) {
        auto* entry = entry_at_cursor(list);
        if (sub(list->items->position, index) == 1) {
            list->selected_position = add(index, 1);
            list->selected = entry;
            entry->selected = 1;
            found = 1;
        } else {
            entry->selected = 0;
        }
        GLL_Next(list->items);
    }
    return found;
}

Word SList_GetSelectedCoords(SList* list, Word* left, Word* top, Word* right, Word* bottom) {
    if (list->selected_position == 0) {
        return 0;
    }
    *left = sub(list->left, list->scroll_x);
    *right = list->right;
    const auto y = add(sub(mul(sub(list->selected_position, 1), list->row_height),
                           list->scroll_y % list->row_height), list->top);
    *top = y;
    *bottom = sub(add(list->row_height, y), 1);
    return 1;
}

void SList_GetClipping(SList* list, Word* left, Word* top, Word* right, Word* bottom) {
    *left = list->left;
    *right = list->right;
    *top = list->top;
    *bottom = list->bottom;
}

void SList_GetDrawing(SList* list, Word* font, Word* selected_font, Word* color,
                                Word* selected_color) {
    *font = list->font;
    *selected_font = list->selected_font;
    *color = list->color;
    *selected_color = list->selected_color;
}

void SList_Delete(SList* list, Word index) {
    if (index < list->items->count) {
        GLL_Goto(list->items, add(index, 1));
        release_entry(list, GLL_Remove(list->items));
        if (sub(list->selected_position, index) == 1) {
            list->selected_position = 0;
            list->selected = nullptr;
        }
        SList_Scroll(list, 0, 0);
    }
}

Word SList_Size(SList* list) {
    return list->items->count;
}

Word SList_FindDataval(SList* list, Word value) {
    GLL_First(list->items);
    while (at_entry(list->items)) {
        if (entry_at_cursor(list)->value == value) {
            return sub(list->items->position, 1);
        }
        GLL_Next(list->items);
    }
    return -1;
}

Word SList_PeekAtXY(SList* list, Word x, Word y, char** name, void** data, Word* value) {
    const auto index = xy_index(list, x, y);
    // Native peek differs from select: no negative-index check, and clearing
    // other entries' selected flags is still a side effect.
    if (index >= list->items->count) {
        return -1;
    }
    GLL_Goto(list->items, add(index, 1));
    auto* entry = entry_at_cursor(list);
    clear_other_selections(list, entry);
    if (name) {
        *name = static_cast<char*>(entry->name);
    }
    if (data) {
        *data = entry->data;
    }
    if (value) {
        *value = entry->value;
    }
    return index;
}

} // namespace dk
