#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct TextfileParser;
struct TextfileSprite;

std::int32_t Textfile_C2BuildingType(const char* name);
std::int32_t Textfile_C2OverlayType(const char* name);
std::int32_t Textfile_ParseSetSide(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* side);
std::int32_t Textfile_ParseSetImageSortHeight(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* height);
std::int32_t Textfile_ParseSetDescription(TextfileParser* parser, std::int32_t token_consumed, char* text, std::uint32_t capacity);
std::int32_t Textfile_ParseSetCPULoad(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* load);
std::int32_t Textfile_ParseSetCost(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* cost, std::int32_t* time);
std::int32_t Textfile_ParseSetRequirements(TextfileParser* parser, std::int32_t token_consumed,
    std::uint16_t* type, std::uint16_t* makers, std::uint16_t* prerequisites,
    std::uint16_t* equivalence, std::uint8_t* tech_level);
std::int32_t Textfile_ParseSetHitpoints(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* first, std::int32_t* second);
std::int32_t Textfile_UnitLocationOK(std::int32_t x, std::int32_t y, std::int32_t level);
std::int32_t Textfile_ParseSetDefense(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* defense, std::int32_t* strength);
std::int32_t Textfile_ParseCanRepair(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* flag);
std::int32_t Textfile_ParseCanHeal(TextfileParser* parser, std::int32_t token_consumed, std::int32_t* flag);
TextfileSprite* Textfile_SearchLoadSprite(const char* filename);
void Textfile_ReloadSprite(TextfileSprite* sprite);

} // namespace dk
