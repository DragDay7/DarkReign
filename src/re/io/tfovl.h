#pragma once

#include "core/dk_structs.h"

namespace dk {

struct TextfileParser;

int Textfile_ParseSetMaxThingLevels(TextfileParser* parser, int consumed);
int Textfile_ParseOverlaySetHealthExplosion(OVERLAY_TYPE* type, TextfileParser* parser, int consumed);
int Textfile_ParseSetLevel(OVERLAY_TYPE* type, TextfileParser* parser, int consumed);
int Textfile_ParseSetThingImage(OVERLAY_TYPE* type, TextfileParser* parser, int consumed);
int Textfile_ParseSetThingShadowImage(OVERLAY_TYPE* type, TextfileParser* parser, int consumed);
int Textfile_ParseCanBeMorphedInto(OVERLAY_TYPE* type, TextfileParser* parser, int consumed);
int Textfile_ParseTerraformDestroys(OVERLAY_TYPE* type, TextfileParser* parser, int consumed);
void Textfile_CreateOvlMenuImage(OVERLAY_TYPE* type);
int Textfile_ParseDefineThingType(TextfileParser* parser, int consumed);
int Textfile_LoadEffectTypes(const char* filename, int packed);
int Textfile_ParseSetTerrainOffense(TextfileParser* parser, int consumed);
int Textfile_ParseDefineEffectType(TextfileParser* parser, int consumed);
int Textfile_ParseSetEffect(TextfileParser* parser, int consumed, EFFECT_TYPE* type);
int Textfile_ParseSetOvlEffect(TextfileParser* parser, EFFECT_TYPE* type);
int Textfile_ParseDefineOvlEffect(TextfileParser* parser, int consumed);
int Textfile_LoadOvlEffects(const char* filename, int packed);
int Textfile_LoadOvlTypes(const char* filename, int packed);
using OverlayImageProgress = void (*)(const char*);
void Textfile_ReCreateOverlayMenuImages(OverlayImageProgress progress);

} // namespace dk

// The match at 0x00460589 is inside Textfile_ParseSetMaxThingLevels's prologue.
