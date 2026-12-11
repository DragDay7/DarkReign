#pragma once

#include "core/dk_structs.h"

namespace dk {

inline void sprite_empty_entry() {} // The original entry is a no-op.

void Sprite_Init();
void Sprite_Done();
void Sprite_SetPackClass(const std::int32_t* primary, const std::int32_t* alternate);
// v1.4 only reads ECX, but callee-pops the third argument (ret 4).
SPRITE* Sprite_Load(const char* path, int unused_edx, int unused_stack);
void Sprite_FreeHeader(SPRITE* sprite);
void Sprite_FreeData(SPRITE* sprite);
void Sprite_Free(SPRITE* sprite);
int Sprite_Caps(const SPRITE* sprite);
int Sprite_Frames(const SPRITE* sprite);
int Sprite_Rotations(const SPRITE* sprite);
int Sprite_Sections(const SPRITE* sprite);
int Sprite_XSize(const SPRITE* sprite);
int Sprite_YSize(const SPRITE* sprite);
void Sprite_SectionInfo(const SPRITE* sprite, int index, SPRITE_SECTION* section);
void Sprite_HotspotInfo(const SPRITE* sprite, int index, int frame, int rotation, SPRITE_HOTSPOT* hotspot);
std::uint8_t* Sprite_Pixmap(const SPRITE* sprite, int frame, int rotation);
void Sprite_Section(const SPRITE* sprite, int index, int* x, int* y);
int Sprite_Hotspot(const SPRITE* sprite, int index, int frame, int rotation, int* x, int* y);
const char* Sprite_Name(const SPRITE* sprite);
int Sprite_MaxYSize();
int Sprite_CompareGeometry(const SPRITE* first, const SPRITE* second);
int Sprite_CopyFree(SPRITE* dest, SPRITE* source);
void Save_GetSprites();

// The unmatched bare RET at 0x00423C30 is not a hook entry.

} // namespace dk
