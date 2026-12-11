#pragma once

#include "menus/mm_instant_button.h"

namespace dk::mm_instant {

void PopulateMainPageControls(Layer* page); // 0056D0BB–0056E865
bool ApplyMultiplayerMainMenuCovers(TILE_BITMAP* bitmap);

void MainPageInit(Layer* root);
#ifdef DARKREIGN_PORTMASTER
void HandheldOptionsPageInit(Layer* root);
#endif
void MainPagePoll(Mouse* mouse);
int MainPageCheckName();
int MainPageActiveNet(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
int MainPageLanDiscovery(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
int MainPageInternet(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
int MainPageReturn(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
ButtonPoint* MainPageAssignPoint(ButtonPoint*, void*, ButtonPoint* result, const ButtonPoint*);

} // namespace dk::mm_instant

#define DK_MM_MAIN_PAGE_BINDINGS(X) \
    X(0x0056CF60U, mm_instant::MainPageInit, "MultiMenu:Mm_main.obj") \
    X(0x0056ED00U, mm_instant::MainPagePoll, "MultiMenu:Mm_main.obj") \
    X(0x0056F010U, mm_instant::MainPageInternet, "MultiMenu:Mm_main.obj") \
    X(0x0056F070U, mm_instant::MainPageActiveNet, "MultiMenu:Mm_main.obj") \
    X(0x0056F1C0U, mm_instant::MainPageLanDiscovery, "MultiMenu:Mm_main.obj") \
    X(0x0056F2E0U, mm_instant::MainPageReturn, "MultiMenu:Mm_main.obj") \
    X(0x0056F330U, mm_instant::MainPageCheckName, "MultiMenu:Mm_main.obj") \
    X(0x0056F470U, mm_instant::MainPageAssignPoint, "MultiMenu:Mm_main.obj")
