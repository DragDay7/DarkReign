#pragma once

#include "core/dk_structs.h"

#include <cstdio>

namespace dk {

struct TextfileParser;
using ScenarioFile = std::FILE;

int Textfile_AllianceParse(TextfileParser* parser, int team);
int Textfile_FSMParse(TextfileParser* parser, int team);
void Textfile_FSMLoadTeam(int team, const char* filename);
void Textfile_FSMLoadAll();
int Textfile_EndParse(TextfileParser* parser, int team);
int Textfile_EndMakeFilename(char* output, const char* filename);
void Textfile_EndLoadTeam(int team, const char* filename);
void Textfile_EndLoadAll();
using ScenarioProgress = void (*)(const char*);
void Textfile_ScenarioLoad(ScenarioProgress progress);
bool Textfile_ScenarioAssetsPresent();
int Textfile_ScenarioLoadTeam(TextfileParser* parser);
int Textfile_Interpreter(TextfileParser* parser);
int Textfile_ParseSetDefaultTeam(TextfileParser* parser, int consumed);
int Textfile_ParseSetTeamSide(TextfileParser* parser, int consumed);
int Textfile_ParsePutUnitAt(TextfileParser* parser, int consumed, int damaged);
void Textfile_ParseSetTactAI(TextfileParser* parser, int consumed);
void Textfile_ParseSetSOrderAutomove(TextfileParser* parser, int consumed);
void Textfile_ParseSetSOrderTrail(TextfileParser* parser, int consumed);
WAYPOINT* Textfile_ParseAddWaypoint(TextfileParser* parser, int consumed);
int Textfile_ParseAddBuildingAt(TextfileParser* parser, int consumed, int damaged);
int Textfile_ParseAddThingAt(TextfileParser* parser, int consumed);
int Textfile_ScenarioSave();
int Textfile_ScenWriteGlobal(ScenarioFile* file);
int Textfile_ScenWriteTeamStuff(ScenarioFile* file);
int Textfile_ScenWriteUnits(ScenarioFile* file);
int Textfile_ScenWriteBuildings(ScenarioFile* file);
int Textfile_ScenWriteThings(ScenarioFile* file);
int Textfile_WriteRegion(REGION* region, void* file);
int Textfile_ScenWriteRegions(ScenarioFile* file);

} // namespace dk

// The match at 0x004A8C39 is inside Textfile_ParseSetTeamSide's prologue.
