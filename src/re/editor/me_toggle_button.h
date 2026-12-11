#pragma once

#include "menus/mm_instant_button.h"

namespace dk::mm_instant {

std::size_t TickButtonStorageSize() noexcept;
std::size_t ToggleButtonStorageSize() noexcept;

TIButton* ConstructTextTIButtonTick(TIButton*, void*, const char*, LayerEvent,
                                              const NativeRect* bounds, const NativeRect* inset,
                                              const char* title, InterfaceFont* normal,
                                              InterfaceFont* focus, InterfaceFont* active,
                                              int* value, int pressed, int released);
TIButton* ConstructBitmapTIButtonTick(TIButton*, void*, const char*, LayerEvent,
                                                const NativeRect* bounds, const NativeRect* inset,
                                                const Bitmap* normal_mark, const Bitmap* focus_mark,
                                                int* value, int pressed, int released);
void DrawTIButtonTick(TIButton*, void*, const NativeRect*);
void UpdateTIButtonTick(TIButton*, void*, int event, mm_instant_ui::Mouse*);
void InitTIButtonTick(TIButton*, void*);
const char* StatTIButtonTick(TIButton*, void*);
void LoadTIButtonTickLanguage(TIButton*, void*);
TIButton* DeleteTIButtonTick(TIButton*, void*, unsigned flags);

TIButton* ConstructTextTIButtonToggle(TIButton*, void*, const char*, LayerEvent,
                                                const NativeRect*, const String* on_title,
                                                const String* off_title, InterfaceFont* normal,
                                                InterfaceFont* focus, InterfaceFont* active,
                                                int* value, int on, int off);
TIButton* ConstructBitmapTIButtonToggle(TIButton*, void*, const char*, LayerEvent,
                                                  const NativeRect*, const Bitmap* normal,
                                                  const Bitmap* normal_focus, const Bitmap* active,
                                                  const Bitmap* active_focus, const String* on_title,
                                                  const String* off_title, InterfaceFont* normal_font,
                                                  InterfaceFont* focus_font, InterfaceFont* active_font,
                                                  int* value, int on, int off);
void UpdateTIButtonToggle(TIButton*, void*, int event, mm_instant_ui::Mouse*);
void DrawTIButtonToggle(TIButton*, void*, const NativeRect*);
void LoadTIButtonToggleLanguage(TIButton*, void*);
TIButton* DeleteTIButtonToggle(TIButton*, void*, unsigned flags);

} // namespace dk::mm_instant
