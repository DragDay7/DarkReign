#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_ui.h"

namespace dk::mm_instant { struct TIButton; }
namespace dk { struct ME_MENU_BAR; }

namespace dk::me_orders {

struct Behaviour {
    int tenacity;
    int preservation_position;
    int autonomy;
};
struct Orders {
    mm_instant::TIButton* order_buttons[3];
    ME_MENU_BAR* menus[4];
    int order;
    Behaviour behaviour;
    Behaviour defaults;
    Behaviour masks;
    int order_mask;
};
Orders& EditorOrders() noexcept;

void InitLayer(ME_EDITOR_PREFIX*, void*);
void OnNewScenario(void*, void*);
void OnSelect(void*, void*);
void OnDeselect(void*, void*);
void RefreshButtons(void*, void*);
using mm_instant_ui::Mouse;
using mm_instant_ui::Object;
int OrderChanged(Object*, int, Mouse*);
int BehaviourChanged(Object*, int, Mouse*);
int Guard(Object*, int, Mouse*);
int Pursue(Object*, int, Mouse*);
int Default(Object*, int, Mouse*);
int SetDefault(Object*, int, Mouse*);

} // namespace dk::me_orders

// The editor's layer initialization calls 005076E0 before the indexed callbacks.
