#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct GLL;

struct SListRect {
    std::int32_t x, y, width, height;
};

using SListDrawCallback = void (*)(std::int32_t index, std::int32_t x, std::int32_t y,
                                            char* name, void* data, std::int32_t value,
                                            std::int32_t selected, SListRect* clip);
using SListReleaseCallback = void (*)(char* name, void* data, std::int32_t value);

struct SListEntry {
    void* name; // Owned char buffer; native release receives this slot's address.
    void* data;
    std::int32_t value;
    std::int32_t selected;
    std::int32_t width;
};

struct SList {
    GLL* items;
    std::int32_t left, top, right, bottom;
    std::uint32_t flags;
    std::int32_t font, selected_font;
    std::int32_t columns, column_width, row_height, measured_width;
    std::int32_t selected_position; // One-based, zero when unset.
    std::int32_t scroll_x, scroll_y;
    std::int32_t color, selected_color;
    SListDrawCallback draw;
    SListReleaseCallback release;
    SListEntry* selected;
};


// Native SList routines depend on the executable's font, graphics, and CRT imports.
SList* SList_Create(std::int32_t left, std::int32_t top, std::int32_t right,
                              std::int32_t bottom, std::uint32_t flags, std::int32_t row_height,
                              SListDrawCallback draw, SListReleaseCallback release);
void SList_Destroy(SList* list);
void SList_SetColumns(SList* list, std::int32_t columns, std::int32_t width);
void SList_SetDrawing(SList* list, std::int32_t font, std::int32_t selected_font,
                                std::int32_t color, std::int32_t selected_color);
std::int32_t SList_Add(SList* list, std::int32_t index, const char* name,
                                void* data, std::int32_t value, std::int32_t width);
void SList_Clear(SList* list);
std::int32_t SList_ReadDirStructureSave(SList* list, const char* directory);
std::int32_t SList_ReadDirStructure(SList* list, const char* directory, std::uint32_t flags);
void SList_Display(SList* list);
std::int32_t SList_Scroll(SList* list, std::int32_t delta_x, std::int32_t delta_y);
std::int32_t SList_SelectAtXY(SList* list, std::int32_t x, std::int32_t y, std::int32_t toggle);
char* SList_CurrDisplayName(SList* list);
std::int32_t SList_GetSelected(SList* list, char** name, void** data, std::int32_t* value);
std::int32_t SList_ChangeSelected(SList* list, const char* name, void* data,
                                           std::int32_t value, std::int32_t width);
std::int32_t SList_SetSelectedIndex(SList* list, std::int32_t index);
std::int32_t SList_GetSelectedCoords(SList* list, std::int32_t* left, std::int32_t* top,
                                              std::int32_t* right, std::int32_t* bottom);
void SList_GetClipping(SList* list, std::int32_t* left, std::int32_t* top,
                                 std::int32_t* right, std::int32_t* bottom);
void SList_GetDrawing(SList* list, std::int32_t* font, std::int32_t* selected_font,
                                std::int32_t* color, std::int32_t* selected_color);
void SList_Delete(SList* list, std::int32_t index);
std::int32_t SList_Size(SList* list);
std::int32_t SList_FindDataval(SList* list, std::int32_t value);
std::int32_t SList_PeekAtXY(SList* list, std::int32_t x, std::int32_t y,
                                    char** name, void** data, std::int32_t* value);

} // namespace dk
