#pragma once

#include <cstdint>

namespace dk {

struct SHELL_ARCHIVE_NODE;
struct REDWIN_WINDOW;
struct EDIT_ZONE;
struct GRAPH_CLIP_RECT;
struct ShellProgressState;

int Shell_Configure();
char* shellStringGet(const char* key);
void shellBriefingLoad(const char* name);
const char* shellToken(char* token, const char* input);
const char* shellCreateLine(char* line, const char* input, int font, int width, int capacity);
const char* shellBriefingFind(int section);
void shellBriefingParse(const char*, int, REDWIN_WINDOW*, int, int);
REDWIN_WINDOW* shellSmkAnim(REDWIN_WINDOW*, const char*, std::uintptr_t, std::uintptr_t, std::uintptr_t);
void Shell_MiniMap_Load(const char*, void*);
std::intptr_t shellProcDIAL(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcPOPP(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcSTAT(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcDelay(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
void shellScenarioSet(int mission, int campaign);
void shellSmackPlay(const char* file);
REDWIN_WINDOW* shellButton(REDWIN_WINDOW* parent, int x, int y, int width, int height, std::uintptr_t action, const char* label);
REDWIN_WINDOW* shellButtonExp(REDWIN_WINDOW* parent, int x, int y, int width, int height, std::uintptr_t action, const char* label);
REDWIN_WINDOW* shellButtonBlue(REDWIN_WINDOW* parent, int x, int y, int width, int height, std::uintptr_t action, const char* label);
REDWIN_WINDOW* shellButtonGraphic(REDWIN_WINDOW*, int, int, int, int, std::uintptr_t, const char*, const char*,
                                             std::uintptr_t, std::uintptr_t);
REDWIN_WINDOW* shellButtonGraphicT2(REDWIN_WINDOW*, int, int, int, int, std::uintptr_t, const char*, const char*,
                                               const char*, std::uintptr_t, std::uintptr_t);
REDWIN_WINDOW* shellButtonGraphic3(REDWIN_WINDOW*, int, int, int, int, std::uintptr_t, const char*, const char*,
                                              std::uintptr_t, std::uintptr_t, int);
REDWIN_WINDOW* shellButtonGraphic2(REDWIN_WINDOW*, int, int, int, int, std::uintptr_t, const char*, int, int, const char*,
                                              std::uintptr_t, std::uintptr_t);
REDWIN_WINDOW* shellButtonGraphicExp(REDWIN_WINDOW*, int, int, int, int, std::uintptr_t, const char*, const char*,
                                                std::uintptr_t, std::uintptr_t);
REDWIN_WINDOW* shellGraphic(REDWIN_WINDOW*, int, int, const char*);
void shellSetupCubeArrows(REDWIN_WINDOW*, const char*, const char*, const char*, const char*);
void Shell_Single_Draw_CD(int reason);
std::intptr_t shellProcMain(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcSettings(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcSingle(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
int Shell_Is_Fixed_Mission(const char*);
int Shell_Is_Custom_Mission(const char*);
int Shell_Get_Side_Name(char*, unsigned);
void Shell_Fill_In_Scenario_Data(const char*, const char*, REDWIN_WINDOW*, REDWIN_WINDOW*, REDWIN_WINDOW*);
std::intptr_t shellProcCustom(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
void Shell_Load_Save_New(int* result, const char* name);
void Shell_Load_Draw_Editing(EDIT_ZONE*);
void Shell_Options_Start_Editing(int*, const char*, EDIT_ZONE*, char*, int*);
std::intptr_t shellProcLoad(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
void DisplayArchClear();
SHELL_ARCHIVE_NODE* DisplayArch(REDWIN_WINDOW*, SHELL_ARCHIVE_NODE*);
std::intptr_t shellProcArchive(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
void UpdateMissionStates(REDWIN_WINDOW*, int, int, REDWIN_WINDOW*, REDWIN_WINDOW*);
std::intptr_t shellProcMissions(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcMissionBriefing(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcMissionOptions(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcTraining(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcExpansionBriefing(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcExpansionMissions(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcExpansionDebrief(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcFactionBriefing(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
std::intptr_t shellProcCampaignDebrief(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
SHELL_ARCHIVE_NODE* MakeMenuTreeNode(const char* const* labels, int count);
SHELL_ARCHIVE_NODE* MakeTextTreeNode(int start, int length, const char* contents);
SHELL_ARCHIVE_NODE* LinkTree(SHELL_ARCHIVE_NODE* root, SHELL_ARCHIVE_NODE* child, const char* path);
SHELL_ARCHIVE_NODE* ParseArchive();
void shellCalcMaxes(std::int32_t* output, int count);
std::intptr_t shellProcStats(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
int shellNextCharPrintable(const char* text);
int shellNextCharNotEnd(const char* text);
void shellTextParse(const char*, REDWIN_WINDOW*, int, int);
void Shell_Load_A_Credits_File(const char* name, void** buffer);
void Shell_Load_Credits();
void Shell_Trash_Credits();
int Shell_Display_Credits(const GRAPH_CLIP_RECT*, int);
std::intptr_t Shell_Proc_Credits(REDWIN_WINDOW*, unsigned, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
void shellCubeRotate();
void DestroyArchive(SHELL_ARCHIVE_NODE* node);
void shellStartup();
void shellShutdown();
void shellPlayIntro(const char* name);
void shellCDInit();
void shellRun();
void shellLoadCampaignProgress();
void shellRestoreSaveProgress(const ShellProgressState& info);
void shellReset();
void shellSaveStatistics();
void shellSaveWin(int won);
void shellNextDebriefInstant();
void shellNextDebriefMulti();
void shellNextMainMenu();

} // namespace dk
