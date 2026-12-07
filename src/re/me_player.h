#pragma once

namespace dk {

struct ME_EDITOR_PREFIX;
namespace mm_instant_ui {
struct Object;
struct Mouse;
}

int Me_SetStartPosition(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
void Me_UpdateStartCredits();
int Me_StartCreditsUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
int Me_TeamSideUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
int Me_SetEditorStartPosition(ME_EDITOR_PREFIX*, void*, mm_instant_ui::Object*, int event,
                                         mm_instant_ui::Mouse*);
int Me_TeamRelationUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);
int Me_GroupUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*);

} // namespace dk
