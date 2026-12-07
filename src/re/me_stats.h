#pragma once

namespace dk {

struct BUILDING_TYPE;
struct ME_EDITOR_PREFIX;
namespace mm_instant {
struct Layer;
struct String;
}
namespace mm_instant_ui {
struct Object;
struct Mouse;
}

struct MeOutstanding {
    mm_instant::Layer* list;
    int team_count;
};
inline MeOutstanding editor_outstanding{};

void Me_UpdateStats();
int Me_TotalBuildingValue(const BUILDING_TYPE*);
void Me_WaterCount(mm_instant::String*);
void Me_CrystalCount(mm_instant::String*);
void Me_OverlayCount(mm_instant::String*);
void Me_TeamUnitCount(mm_instant::String*);
void Me_TotalUnitCount(mm_instant::String*);
void Me_TeamBuildingCount(mm_instant::String*);
void Me_TotalBuildingCount(mm_instant::String*);
void Me_TeamWorth(mm_instant::String*);
void Me_TotalWorth(mm_instant::String*);
void Me_ScenarioChangedText(mm_instant::String*);
void Me_SetTechLevel();
int Me_TechLevelUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
void Me_InitLayerStats(ME_EDITOR_PREFIX*, void*);
void Me_InitLayerStatics(ME_EDITOR_PREFIX*, void*);
void MeOutstanding_UpdateTeams(MeOutstanding*, void*);
void MeOutstanding_Update(MeOutstanding*, void*);

} // namespace dk
