#pragma once

namespace dk {

struct BUILDING_TYPE;
struct GAME_MSG;
struct TextfileParser;
using BuildingSpriteProgress = void (*)(const char*);

#define DK_TFBUILD_TYPE_PARSERS(X) \
    X(0x00437C60U, Textfile_ParseSetTransportUnit, "Tfbuild.obj") \
    X(0x00437DC0U, Textfile_ParseIsDecoyOf, "Tfbuild.obj") \
    X(0x004380C0U, Textfile_ParseIsUpgradeOf, "Tfbuild.obj") \
    X(0x00438210U, Textfile_ParseSetSell, "Tfbuild.obj") \
    X(0x004382C0U, Textfile_ParseSetResource, "Tfbuild.obj") \
    X(0x004383D0U, Textfile_ParseSetResourceSale, "Tfbuild.obj") \
    X(0x004384C0U, Textfile_ParseSupplyResource, "Tfbuild.obj") \
    X(0x004385C0U, Textfile_ParseNeedResource, "Tfbuild.obj") \
    X(0x00438690U, Textfile_ParseSetOffOnTimes, "Tfbuild.obj") \
    X(0x00438720U, Textfile_ParseCanRearm, "Tfbuild.obj") \
    X(0x004387A0U, Textfile_ParseCanRearmFlyer, "Tfbuild.obj") \
    X(0x00438820U, Textfile_ParseCanMake, "Tfbuild.obj") \
    X(0x004388A0U, Textfile_ParseSetSpyType, "Tfbuild.obj") \
    X(0x00438A50U, Textfile_ParseBuildSetHealthExplosion, "Tfbuild.obj") \
    X(0x00438C40U, Textfile_ParseIsBridge, "Tfbuild.obj") \
    X(0x00438CC0U, Textfile_ParseIsNotBuilderEater, "Tfbuild.obj") \
    X(0x00438D40U, Textfile_ParseIsBuiltFromEdge, "Tfbuild.obj") \
    X(0x00438E40U, Textfile_ParseIsTeleport, "Tfbuild.obj") \
    X(0x00439230U, Textfile_ParseSetBuildingImages, "Tfbuild.obj") \
    X(0x004393B0U, Textfile_ParseSetBuildingShadowImage, "Tfbuild.obj") \
    X(0x00439460U, Textfile_ParseSetBay, "Tfbuild.obj") \
    X(0x00439550U, Textfile_ParseSetRooms, "Tfbuild.obj") \
    X(0x00439630U, Textfile_ParseSetSeeingRange, "Tfbuild.obj") \
    X(0x004396F0U, Textfile_ParseSetSeeingHeight, "Tfbuild.obj") \
    X(0x004397B0U, Textfile_ParseSetRadar, "Tfbuild.obj") \
    X(0x004399B0U, Textfile_ParseSetRepairCost, "Tfbuild.obj") \
    X(0x00439AA0U, Textfile_ParseSetForbiddenRange, "Tfbuild.obj") \
    X(0x00439B50U, Textfile_ParseSetForbiddenException, "Tfbuild.obj") \
    X(0x00439BD0U, Textfile_ParseSetEfficiencyHitPoints, "Tfbuild.obj") \
    X(0x00439D20U, Textfile_ParseSetEfficiencyResource, "Tfbuild.obj")

#define DK_TFBUILD_DECLARE_TYPE(va, name, obj) \
    int name(BUILDING_TYPE* type, TextfileParser* parser, int consumed);
DK_TFBUILD_TYPE_PARSERS(DK_TFBUILD_DECLARE_TYPE)
#undef DK_TFBUILD_DECLARE_TYPE

int Textfile_ParseSetMsg(TextfileParser* parser, GAME_MSG** message);
int Textfile_ParseSetDeathSfx(BUILDING_TYPE* type, TextfileParser* parser);
int Textfile_ParseSetInterface(BUILDING_TYPE* type, TextfileParser* parser);
int Textfile_ParseActivePart(BUILDING_TYPE* type, TextfileParser* parser, int consumed, const char* command);
int Textfile_ParseAssociatedUnit(BUILDING_TYPE* type, TextfileParser* parser, int consumed, const char* command);
int Textfile_ParseSetStealTime(BUILDING_TYPE* type, TextfileParser* parser);
int Textfile_ParseSetGroup(TextfileParser* parser, int consumed, BUILDING_TYPE* type);
int Textfile_ParseSetCPUGainPercent(TextfileParser* parser, int consumed, int* value);
int Textfile_ParseSetEquivalentBuilding(TextfileParser* parser, int consumed, char* name, int capacity);
int Textfile_LoadBuildingTypes(const char* filename, int packed);
int Textfile_ParseSetBuildingAnimation(BUILDING_TYPE* type, TextfileParser* parser, int index);
int Textfile_ParseSetBuildingActionIndicator(BUILDING_TYPE* type, TextfileParser* parser, int index);
int Textfile_ParseDefineBuildingType(TextfileParser* parser, int consumed);
void Textfile_ReloadBuildingSprites(BuildingSpriteProgress progress);

} // namespace dk
