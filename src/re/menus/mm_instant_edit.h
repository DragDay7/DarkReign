#pragma once

#include "menus/mm_instant_layers.h"

namespace dk::mm_instant {

struct DesktopKey;
struct Edit {
    const std::uintptr_t* table;
    Layer* sibling;
    Layer* child;
    Layer* parent;
    NativeRect rect;
    unsigned object_flags;
    LayerEvent event;
    String name;
    String secondary_name;
    void* field_44;
    unsigned edit_flags;
    String* backing;
    char* text;
    unsigned filter;
    int capacity;
    int caret;
    int first;
    unsigned caret_flags;
    InterfaceFont* font;
    NativePoint inset;
    int text_x;
    int caret_colour;
    std::uint32_t blink_tick;
    int justification;
};
inline constexpr std::size_t edit_size = sizeof(Edit);
struct EditCharacterSets {
    const char *lowercase, *uppercase, *digits, *space, *period;
    const char *punctuation, *hexadecimal, *backslash, *colon, *word_break;
};
inline EditCharacterSets character_sets{};

// TIEdit thiscall adapters: ECX is the storage, EDX is unused, and
// both native entries pop the eleven arguments on the stack (RET 0x2C).
Edit* ConstructEditBuffer(Edit*, void*, const char* name, LayerEvent,
                                     const NativeRect*, const NativePoint*, int justification,
                                     char* buffer, unsigned filter, int first, int capacity,
                                     int caret_colour, InterfaceFont*); // 005AE440
Edit* ConstructEditString(Edit*, void*, const char* name, LayerEvent,
                                     const NativeRect*, const NativePoint*, int justification,
                                     String* value, unsigned filter, int first, int capacity,
                                     int caret_colour, InterfaceFont*); // 005AE570
Edit* ConstructOwnedEdit(Edit*, void*, const char*, LayerEvent, const NativeRect*,
                                    const NativePoint*, int justification, unsigned filter, int first,
                                    int capacity, int caret_colour, InterfaceFont*);
Edit* ConstructIOEditBuffer(Edit*, void*, const char*, LayerEvent,
                                      const NativeRect*, char*, unsigned filter, int first, int capacity);
Edit* ConstructIOEditString(Edit*, void*, const char*, LayerEvent,
                                      const NativeRect*, String*, unsigned filter, int first, int capacity);
Edit* ConstructOwnedIOEdit(Edit*, void*, const char*, LayerEvent,
                                     const NativeRect*, unsigned filter, int first, int capacity);
void UpdateEditJustification(Edit*, void*);
void SetupIOEditLanguage();
void InitializeIOEditLanguage(const char* (*lookup)(const char*, int, const char*));
void GainIOEditFocus(Edit*, void*);
void LoseIOEditFocus(Edit*, void*, int commit);
void UpdateIOEdit(Edit*, void*, Layer** route, int event, mm_instant_ui::Mouse*);

void DrawEdit(Edit*, void*, const NativeRect*);
void UpdateEdit(Edit*, void*, Layer** route, int event, mm_instant_ui::Mouse*);
void KeyUpdateEdit(Edit*, void*, Layer** route, DesktopKey*);
void MessageEdit(Edit*, void*, int message, mm_instant_ui::Mouse*, void* payload);
void ClearEdit(Edit*, void*);
void DestroyEdit(Edit*, void*);
Edit* DeleteIOEdit(Edit*, void*, unsigned flags);
Edit* DeleteEdit(Edit*, void*, unsigned flags);

} // namespace dk::mm_instant
