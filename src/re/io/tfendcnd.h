#pragma once

namespace dk {

struct TextfileParser;
struct END_CRITERIA;
struct END_CONDITION;
struct END_STATE;
struct END_TREE;
struct GLL;

#define DK_TFENDCND_CRIT_PARSERS(X) \
    X(0x0049A320U, Textfile_ParseCritBoolean, "Tfendcnd.obj") \
    X(0x0049A4A0U, Textfile_ParseCritUseRegion, "Tfendcnd.obj") \
    X(0x0049A5A0U, Textfile_ParseCritHoldRegion, "Tfendcnd.obj") \
    X(0x0049A6B0U, Textfile_ParseCritInRegion, "Tfendcnd.obj") \
    X(0x0049A760U, Textfile_ParseCritTeamInRegion, "Tfendcnd.obj") \
    X(0x0049A870U, Textfile_ParseCritBuildBuilding, "Tfendcnd.obj") \
    X(0x0049A980U, Textfile_ParseCritBuildUnit, "Tfendcnd.obj") \
    X(0x0049AA50U, Textfile_ParseCritMoveUnitsToRegion, "Tfendcnd.obj") \
    X(0x0049AB40U, Textfile_ParseCritCollectResource, "Tfendcnd.obj") \
    X(0x0049AB50U, Textfile_ParseCritCollectGenericResource, "Tfendcnd.obj") \
    X(0x0049AB60U, Textfile_ParseCritKillTeamUnits, "Tfendcnd.obj") \
    X(0x0049ABC0U, Textfile_ParseCritStealPlan, "Tfendcnd.obj") \
    X(0x0049ACC0U, Textfile_ParseCritDestroyTeamBuildings, "Tfendcnd.obj") \
    X(0x0049ACD0U, Textfile_ParseCritDestroyEnemyBuildings, "Tfendcnd.obj") \
    X(0x0049ACE0U, Textfile_ParseCritHaveCredits, "Tfendcnd.obj") \
    X(0x0049ACF0U, Textfile_ParseCritFlag, "Tfendcnd.obj") \
    X(0x0049AD20U, Textfile_ParseCritDestroyBuildingType, "Tfendcnd.obj")

#define DK_TFENDCND_DECLARE_CRIT(va, name, obj) \
    int name(TextfileParser* parser, END_CRITERIA* criteria);
DK_TFENDCND_CRIT_PARSERS(DK_TFENDCND_DECLARE_CRIT)
#undef DK_TFENDCND_DECLARE_CRIT

int Textfile_ParseDefineSpecialForces(TextfileParser* parser);
void* Textfile_ParseHaveSpecialForces(TextfileParser* parser);
void* Textfile_ParseTriggerSpecialForces(TextfileParser* parser);
int Textfile_ParseReleaseSpecialForces(TextfileParser* parser);
void* Textfile_ParseGiveSpecialForces(TextfileParser* parser);
void* Textfile_ParseGiveCredits(TextfileParser* parser, int fallback_team);
void* Textfile_ParseSetFlag(TextfileParser* parser, int unused);
char* Textfile_ParseTriggerMessage(TextfileParser* parser);
int* Textfile_ParseActionSetAlliance(TextfileParser* parser);
int Textfile_ParseDefineRegion(TextfileParser* parser, int consumed);
int Textfile_ParseCriteria(TextfileParser* parser, END_CRITERIA** out);
int Textfile_ParseCritUnary(TextfileParser* parser, END_CRITERIA* criteria, int has_parameter);
int Textfile_ParseCritDestroyItem(TextfileParser* parser, END_CRITERIA* criteria, int has_parameter);
END_CONDITION* Textfile_ParseDefineCondition(TextfileParser* parser);
void Textfile_ScenWriteCondTree(void* stream, END_TREE* tree);
int Textfile_WriteIntegerList(void* stream, GLL* list, int indent);
int Textfile_WriteCriteria(void* stream, END_CRITERIA* criteria, int indent);
void* Textfile_ParseAdjustRegionPri(TextfileParser* parser);
END_STATE* Textfile_ParseCondState(TextfileParser* parser, int team);
char* Textfile_ParseDescription(END_TREE* tree, TextfileParser* parser);
int Textfile_ParseDefineCondTree(TextfileParser* parser, int ai, int team);

} // namespace dk
