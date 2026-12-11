#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_layers.h"

namespace dk::me_menu_file {

using mm_instant::Layer;
using mm_instant::String;
using mm_instant_ui::Mouse;
using mm_instant_ui::Object;

struct Progress {
    Layer* popup;
    Layer* slider;
    int completed;
    int total;
    int thumb_position;
    std::uint32_t last_update;
    int percent_width;
};
inline Progress editor_progress{};

inline constexpr bool IsDirectory(unsigned attrib) noexcept {
    return (attrib & 0x10U) != 0;
}

int RandomTerrain(Object*, int, Mouse*);
int AutoEdgeTerrain(Object*, int, Mouse*);
void BlueScreen(ME_EDITOR_PREFIX*, void*);
void UpdateMode(ME_EDITOR_PREFIX*, void*);
void AddArrows(ME_EDITOR_PREFIX*, void*, Layer* slider);
int UpdateScenarioList(Object*, int, Mouse*);
int Quit(Object*, int, Mouse*);
int SaveAs(Object*, int, Mouse*);
int Launch(Object*, int, Mouse*);
int ReturnToMenu(Object*, int, Mouse*);
int GameType(Object*, int, Mouse*);
void ScenarioSize(String*);
void ScenarioName(String*);
void ScenarioPlayers(String*);
void InitFileLayer(ME_EDITOR_PREFIX*, void*);
void CloseMap();
void InitMap();
int Create(Object*, int, Mouse*);
int Delete(Object*, int, Mouse*);
int Load(Object*, int, Mouse*);
int Save(Object*, int, Mouse*);
void InitProgress(Progress*, void*, int total, const char* name, const char* heading,
                            const char* caption);
void ProgressUpdate(const char* status);
void LoadFile(ME_EDITOR_PREFIX*, void*);
void BannerWarning(ME_EDITOR_PREFIX*, void*);
Layer* OpenPopup(ME_EDITOR_PREFIX*, void*, const char* name, const char* heading,
                            const char* caption, int show);
void ClosePopup(ME_EDITOR_PREFIX*, void*, Layer*, int modal);
void PopupError(ME_EDITOR_PREFIX*, const char* key, const char* fallback, ...);
int PopupQuery(ME_EDITOR_PREFIX*, int yes_no, const char* key, const char* fallback, ...);
void ScanWildcard(ME_EDITOR_PREFIX*, void*, Layer*, const char* wildcard);
int UpdateFileBox(Object*, int, Mouse*);
int PopupFileBox(ME_EDITOR_PREFIX*, void*, const char* name, const char* heading,
                           String* selected, const char* wildcards);
void SaveFile(ME_EDITOR_PREFIX*, void*);
void SaveFileAs(ME_EDITOR_PREFIX*, void*);
void DeleteScenarioFile(ME_EDITOR_PREFIX*, void*);
int EditCreateMapSize(Object*, int, Mouse*);
void CreateScenarioFile(ME_EDITOR_PREFIX*, void*);
int QuerySave(ME_EDITOR_PREFIX*, void*);
int QueryAutoEdge(ME_EDITOR_PREFIX*, void*);
std::uint32_t ScenarioCrc(ME_EDITOR_PREFIX*, void*);
int ScenarioChanged(ME_EDITOR_PREFIX*, void*);
void ResetScenarioCrc(ME_EDITOR_PREFIX*, void*);

} // namespace dk::me_menu_file

// Several correlated symbols fall inside other bodies; bind only real entries.
// 004EF250 is the ScenarioName prologue; 004EF380, 004F5450, 004F5D80 and
// 004F6B80 are the layer, Save, Create and Save As prologues.
