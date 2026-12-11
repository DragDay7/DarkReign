#pragma once

#include <cstdint>

namespace dk {
struct ME_EDITOR_PREFIX;
struct ME_OBJECT_BRUSH;
namespace mm_instant { struct NativeRect; }
namespace mm_instant_ui { struct Object; struct Mouse; }

namespace me {
ME_EDITOR_PREFIX* InitializeEditorSingleton();
ME_EDITOR_PREFIX* ConstructEditor(ME_EDITOR_PREFIX*, void*);
ME_OBJECT_BRUSH* ConstructObjectBrush(ME_OBJECT_BRUSH*, void*);
int TerrainNextEvent(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int TerrainPreviousEvent(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
void InitializeSystem(ME_EDITOR_PREFIX*, void*);
void Shutdown(ME_EDITOR_PREFIX*, void*);
void InitializeBrushes(ME_EDITOR_PREFIX*, void*);
void ShutdownBrushes(ME_EDITOR_PREFIX*, void*);
void UpdateTeam(ME_EDITOR_PREFIX*, void*);
void UpdateTeamRelations(ME_EDITOR_PREFIX*, void*, int restore);
void UpdateTeamSide(ME_EDITOR_PREFIX*, void*);
void UpdateRegions(ME_EDITOR_PREFIX*, void*);
int ScenarioExists(ME_EDITOR_PREFIX*, void*, const char*);
int ReadScenarioNames(ME_EDITOR_PREFIX*, void*, int select_current);
void RotateMap(ME_EDITOR_PREFIX*, void*);
void RandomiseMap(ME_EDITOR_PREFIX*, void*);
void UnselectLists(ME_EDITOR_PREFIX*, void*);
void UpdateDesktopLists(ME_EDITOR_PREFIX*, void*);
void UpdateDesktop(ME_EDITOR_PREFIX*, void*);
void DrawAltitude(ME_EDITOR_PREFIX*, void*);
void InitializeTooltipLayer(ME_EDITOR_PREFIX*, void*);
void InitializeBigMapLayer(ME_EDITOR_PREFIX*, void*);
void ConstructDesktop(ME_EDITOR_PREFIX*, void*);
void RunEditor(ME_EDITOR_PREFIX*, void*);
void* AllocateEditorObject(std::uint32_t);
void DeleteEditorObject(void*);
mm_instant::NativeRect* CopyEditorRect(mm_instant::NativeRect*, void*, const mm_instant::NativeRect*);
int PaintingCursor(void*, void*);
int MovingCursor(void*, void*);
int PickCursor(void*, void*);
int DragCursor(void*, void*);
void IncreaseObjectBrushSize(void*, void*);
void DecreaseObjectBrushSize(void*, void*);
void NextObjectBrushShape(void*, void*);
void PreviousObjectBrushShape(void*, void*);
void ResetObjectBrushSize(void*, void*);
}
}
