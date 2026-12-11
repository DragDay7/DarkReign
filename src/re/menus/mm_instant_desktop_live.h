#pragma once

#include "menus/mm_instant_desktop.h"

namespace dk::mm_instant {

// Stable source vtables in pinned v1.4 slot order. ConstructDesktop's
// four-argument overload is declared in mm_instant_entry.h.
// The original VGA monochrome diagnostic branch is not admitted.
const DesktopConstructionServices& LiveDesktopConstructionServices();
Desktop* ConstructTacticsDesktopEntry(Desktop*, void*, const char* name, MenuPoll,
                                                  const Bitmap*, const char* asset_directory);
Desktop* ConstructInterfaceDesktopEntry(Desktop*, void*, const char*, MenuPoll);
void DestroyInterfaceDesktopEntry(Desktop*, void*);
void DestroyDesktopTree(Desktop*, void*);
int LoadBitmapPalette(std::uint8_t**, const char* filename, const char* directory);
void* DrawDesktopTip(void* result, int x, int y, const char* tip, void* font);
#ifdef DARKREIGN_PORTMASTER
const Layer* DesktopPadFocusedLayer() noexcept;
#endif

} // namespace dk::mm_instant
