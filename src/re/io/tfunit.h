#pragma once

namespace dk {

struct PART_TYPE;
struct TextfileParser;
struct UNIT_TYPE;

using UnitSpriteProgress = void (*)(const char*);

int Textfile_LoadUnitTypes(const char* filename, int packed);
int Textfile_ParseUnitType(TextfileParser* parser);
PART_TYPE* Textfile_ParsePartType(TextfileParser* parser, UNIT_TYPE* unit);
void Textfile_ReloadUnitSprites(UnitSpriteProgress progress);

} // namespace dk
