#pragma once

#include "core/dk_structs.h"
#include <array>
#include <vector>

namespace dk {

class SaveWriter;
class SaveReader;
struct OrderSaveState {
    struct Entry {
        std::uint8_t type, command, flags;
        std::array<std::uint8_t, 12> payload{};
        std::vector<std::int32_t> selected_ids;
    };
    std::array<std::vector<Entry>, 2> queues;
    std::array<std::vector<std::int32_t>, 9> interpreted, cycle;
    std::vector<std::int32_t> previous;
    int sync_error{};
};
bool Orders_CaptureArchive(OrderSaveState& state);
bool Orders_WriteArchive(SaveWriter& writer, const OrderSaveState& state);
bool Orders_ReadArchive(SaveReader& reader, OrderSaveState& state);
bool Orders_ApplyArchive(const OrderSaveState& state);

using OrderUnitHandler = void (*)(UNIT*, ORDER*);

void Orders_GroupLocation(UNIT_LIST* units, int* x, int* y);
void Orders_UpdateSelected(int team, const UNIT_LIST* units);
void Orders_QueueClear(ORDER_QUEUE* queue);
int Orders_Init();
int Orders_Close();
ORDER* Orders_AllocOrder(int type, int length, int team);
void Orders_FreeOrder(ORDER* order);
void Orders_FreeOrdersList(ORDER* order);
void Orders_Add(ORDER_QUEUE* queue, ORDER* order);
ORDER* Orders_Get(ORDER_QUEUE* queue);
ORDER* Orders_Peek(const ORDER_QUEUE* queue);
int Orders_MoveAll(ORDER_QUEUE* source, ORDER_QUEUE* destination);
int Orders_OrdersQueued();
void Orders_InterpretUnitOrders(ORDER* order, OrderUnitHandler handler);

#define DK_ORDERS_UNIT_INTERPRETERS(X) \
    X(0x004CE7A0U, Orders_InterpretUnitStop, "Orders.obj") \
    X(0x004CE830U, Orders_InterpretUnitRotate, "Orders.obj") \
    X(0x004CE850U, Orders_InterpretUnitFireAtGround, "Orders.obj") \
    X(0x004CE8F0U, Orders_InterpretUnitSelfDestruct, "Orders.obj") \
    X(0x004CE900U, Orders_InterpretDumpResources, "Orders.obj") \
    X(0x004CE910U, Orders_InterpretUnitPhase, "Orders.obj") \
    X(0x004CE930U, Orders_InterpretUnitGrabUnit, "Orders.obj") \
    X(0x004CEC10U, Orders_InterpretUnitScatter, "Orders.obj") \
    X(0x004CEC90U, Orders_InterpretUnitAddLocal, "Orders.obj") \
    X(0x004CECC0U, Orders_InterpretUnitClearLocal, "Orders.obj") \
    X(0x004CECE0U, Orders_InterpretUnitExeLocal, "Orders.obj") \
    X(0x004CECF0U, Orders_InterpretUnitExeGlobal, "Orders.obj") \
    X(0x004CED10U, Orders_InterpretUnitGive, "Orders.obj") \
    X(0x004CED60U, Orders_InterpretUnitMorphIntoUnit, "Orders.obj") \
    X(0x004CED90U, Orders_InterpretUnitMorphIntoOvl, "Orders.obj") \
    X(0x004CEDC0U, Orders_InterpretUnitBoardUnit, "Orders.obj") \
    X(0x004CEDF0U, Orders_InterpretUnitBoardBuilding, "Orders.obj") \
    X(0x004CEE10U, Orders_InterpretUnitTenacity, "Orders.obj") \
    X(0x004CEE40U, Orders_InterpretUnitSelfPreservation, "Orders.obj") \
    X(0x004CEE70U, Orders_InterpretUnitAutonomy, "Orders.obj") \
    X(0x004CF0A0U, Orders_InterpretUnitSabotageBuilding, "Orders.obj") \
    X(0x004CF0C0U, Orders_InterpretUnitPowerSpike, "Orders.obj") \
    X(0x004CF0E0U, Orders_InterpretUnitEmpPulse, "Orders.obj") \
    X(0x004CFC60U, Orders_InterpretDoBlend, "Orders.obj") \
    X(0x004CFC70U, Orders_InterpretDoAlternateState, "Orders.obj") \
    X(0x004CFCA0U, Orders_InterpretGotoRepair, "Orders.obj") \
    X(0x004CFD50U, Orders_InterpretGotoRearm, "Orders.obj") \
    X(0x004CFDF0U, Orders_InterpretRepairSelf, "Orders.obj") \
    X(0x004CFE40U, Orders_InterpretRearmSelf, "Orders.obj") \
    X(0x004CFE90U, Orders_InterpretSetupTransport, "Orders.obj") \
    X(0x004CFF40U, Orders_InterpretAutoMoveOn, "Orders.obj")

#define DK_ORDERS_BUILDING_INTERPRETERS(X) \
    X(0x004CF140U, Orders_InterpretSellBuilding, 0x004CA530U, Build_SellBuilding) \
    X(0x004CF160U, Orders_InterpretCancelBuilding, 0x004CA800U, Build_CancelBuilding) \
    X(0x004CF980U, Orders_InterpretRepairBuilding, 0x004C3FD0U, Build_ToggleRepairing) \
    X(0x004CF9A0U, Orders_InterpretPauseConstruct, 0x004CC510U, Build_PauseConstruction) \
    X(0x004CF9C0U, Orders_InterpretUnpauseConstruct, 0x004CC520U, Build_UnpauseConstruction) \
    X(0x004CF9E0U, Orders_InterpretCancelConstruct, 0x004CC540U, Build_CancelConstruction) \
    X(0x004CFB50U, Orders_InterpretPackBuilding, 0x004C6E00U, Build_DoPackBuilding) \
    X(0x004CFC40U, Orders_InterpretPowerToggle, 0x004CB510U, Build_TogglePowerUse) \
    X(0x004CFC80U, Orders_InterpretSellResource, 0x004C4040U, Build_SellResources)

#define DK_ORDERS_SINGLE_INTERPRETERS(X) \
    X(0x004CE7B0U, Orders_InterpretUnitMoveOrders, "Orders.obj") \
    X(0x004CEA00U, Orders_InterpretFireAtUnit, "Orders.obj") \
    X(0x004CEB20U, Orders_InterpretFireAtBuilding, "Orders.obj") \
    X(0x004CEEA0U, Orders_InterpretConstructBuilding, "Orders.obj") \
    X(0x004CEED0U, Orders_InterpretConstructUnit, "Orders.obj") \
    X(0x004CEF10U, Orders_InterpretClearSelected, "Orders.obj") \
    X(0x004CEF40U, Orders_InterpretAddSelected, "Orders.obj") \
    X(0x004CEFF0U, Orders_InterpretGlobalAddWaypoint, "Orders.obj") \
    X(0x004CF040U, Orders_InterpretDisembark, "Orders.obj") \
    X(0x004CF070U, Orders_InterpretUnitSpy, "Orders.obj") \
    X(0x004CF110U, Orders_InterpretDisembarkBld, "Orders.obj") \
    X(0x004CF180U, Orders_InterpretTeleport, "Orders.obj") \
    X(0x004CF360U, Orders_InterpretDumpLists, "Orders.obj") \
    X(0x004CF770U, Orders_InterpretGiveCredit, "Orders.obj") \
    X(0x004CF860U, Orders_InterpretCheckSync, "Orders.obj") \
    X(0x004CF950U, Orders_InterpretUpgradeBuilding, "Orders.obj") \
    X(0x004CFA00U, Orders_InterpretChangeAlly, "Orders.obj") \
    X(0x004CFB70U, Orders_InterpretUnpackBuilding, "Orders.obj") \
    X(0x004CFBB0U, Orders_InterpretSetBldDest, "Orders.obj") \
    X(0x004CFC00U, Orders_InterpretSetClustDest, "Orders.obj") \
    X(0x004CFF10U, Orders_InterpretAITakeOver, "Orders.obj") \
    X(0x004CFF20U, Orders_InterpretGameSpeed, "Orders.obj") \
    X(0x004CFF70U, Orders_InterpretTacticalAI, "Orders.obj") \
    X(0x004CFFB0U, Orders_InterpretSaveGame, "Orders.obj") \
    X(0x004D0020U, Orders_InterpretMultiPlayerQuit, "Orders.obj") \
    X(0x004D0130U, Orders_InterpretSpeedOrders, "Orders.obj") \
    X(0x004D0140U, Orders_InterpretFlagMap, "Orders.obj")

#define DK_DECLARE_UNIT_INTERPRETER(va, name, obj) void name(UNIT* unit, ORDER* order);
DK_ORDERS_UNIT_INTERPRETERS(DK_DECLARE_UNIT_INTERPRETER)
#undef DK_DECLARE_UNIT_INTERPRETER
#define DK_DECLARE_SINGLE_INTERPRETER(va, name, obj) void name(ORDER* order);
DK_ORDERS_SINGLE_INTERPRETERS(DK_DECLARE_SINGLE_INTERPRETER)
#undef DK_DECLARE_SINGLE_INTERPRETER
#define DK_DECLARE_BUILDING_INTERPRETER(va, name, callee_va, callee) void name(ORDER* order);
DK_ORDERS_BUILDING_INTERPRETERS(DK_DECLARE_BUILDING_INTERPRETER)
#undef DK_DECLARE_BUILDING_INTERPRETER
void Orders_StopAutoMoveAndClearNextState(UNIT* unit);
void Orders_UpdateSelectedUnitsTeam(int team);
void Orders_UpdateSelectedUnits();
int Orders_InterpretOrder();
void Orders_LogOrder(void* stream, ORDER* order);
void Orders_WriteOrder(void* stream, ORDER* order);
ORDER* Orders_ReadOrder(void* stream);
void Orders_WriteOrderQueue(void* stream, ORDER_QUEUE* queue);
void Orders_ReadOrderQueue(void* stream, ORDER_QUEUE* queue);
std::uint32_t Orders_ReadUnitCycle(void* stream);
void hexdump(void* stream, const void* buffer, int size);
void Orders_DumpBuilding(const BUILDING* building, void* stream);
void Orders_DumpUnit(const UNIT* unit, void* stream);

#define DK_ORDERS_QUEUE_SIMPLE(X) \
    X(0x004D1990U, Orders_QueueLocalClear, 0x09) \
    X(0x004D6120U, Orders_QueueDumpLists, 0x2A) \
    X(0x004D6190U, Orders_QueueAITakeOver, 0x3C)
#define DK_ORDERS_QUEUE_SELECTION(X) \
    X(0x004D20C0U, Orders_QueueStop, 0x02) \
    X(0x004D2610U, Orders_QueueSelfDestruct, 0x2E) \
    X(0x004D27C0U, Orders_QueueDumpResources, 0x36) \
    X(0x004D2970U, Orders_QueuePhase, 0x30) \
    X(0x004D2B20U, Orders_QueueUnPhase, 0x31) \
    X(0x004D3CB0U, Orders_QueueUnMorph, 0x35) \
    X(0x004D50E0U, Orders_QueueScatter, 0x21) \
    X(0x004D5BF0U, Orders_QueueRepairSelf, 0x39) \
    X(0x004D5DA0U, Orders_QueueRearmSelf, 0x3A) \
    X(0x004D6440U, Orders_QueueAutoMoveOff, 0x3F) \
    X(0x004D65F0U, Orders_QueueUnitSpecFunc, 0x40)
#define DK_ORDERS_QUEUE_SELECTION_BYTE(X) \
    X(0x004D3210U, Orders_QueueSetAutonomy, 0x1C) \
    X(0x004D33D0U, Orders_QueueSetSelfPreservation, 0x1B) \
    X(0x004D3590U, Orders_QueueSetTenacity, 0x1A) \
    X(0x004D3AE0U, Orders_QueueMorphIntoOvl, 0x1E) \
    X(0x004D3FA0U, Orders_QueueGiveUnits, 0x15) \
    X(0x004D6280U, Orders_QueueAutoMoveOn, 0x3E)
#define DK_ORDERS_QUEUE_SELECTION_ID(X) \
    X(0x004D2CD0U, Orders_QueueGrabUnit, 0x32) \
    X(0x004D4450U, Orders_QueueBoardUnit, 0x1F) \
    X(0x004D4610U, Orders_QueueBoardBuilding, 0x20) \
    X(0x004D5330U, Orders_QueueSabotageBuilding, 0x34) \
    X(0x004D54F0U, Orders_QueuePowerSpike, 0x45) \
    X(0x004D56B0U, Orders_QueueEmpPulse, 0x46) \
    X(0x004D5870U, Orders_QueueGotoRepair, 0x37) \
    X(0x004D5A30U, Orders_QueueGotoRearm, 0x38)
#define DK_ORDERS_QUEUE_ID(X) \
    X(0x004D47D0U, Orders_QueueUpgradeBuilding, 0x19) \
    X(0x004D4850U, Orders_QueueRepairBuilding, 0x22) \
    X(0x004D48D0U, Orders_QueuePauseConstruct, 0x23) \
    X(0x004D4950U, Orders_QueueUnpauseConstruct, 0x24) \
    X(0x004D49D0U, Orders_QueueCancelConstruct, 0x25) \
    X(0x004D4A50U, Orders_QueuePackBuilding, 0x26) \
    X(0x004D5060U, Orders_QueueSellResource, 0x2F) \
    X(0x004D6940U, Orders_QueueSpeedOrders, 0x44)
#define DK_ORDERS_QUEUE_LOCATION(X) \
    X(0x004D3870U, Orders_QueueTeleport, 0x14) \
    X(0x004D4AD0U, Orders_QueueUnpackBuilding, 0x27) \
    X(0x004D4B60U, Orders_QueueSetBldDest, 0x28) \
    X(0x004D4BF0U, Orders_QueueSetClustDest, 0x29) \
    X(0x004D69C0U, Orders_QueueFlagMap, 0x47)

#define DK_DECLARE_ORDER_SIMPLE(va, name, type) void name(int team);
DK_ORDERS_QUEUE_SIMPLE(DK_DECLARE_ORDER_SIMPLE)
#undef DK_DECLARE_ORDER_SIMPLE
#define DK_DECLARE_ORDER_SELECTION(va, name, type) void name(int team, const UNIT_LIST* units);
DK_ORDERS_QUEUE_SELECTION(DK_DECLARE_ORDER_SELECTION)
#undef DK_DECLARE_ORDER_SELECTION
#define DK_DECLARE_ORDER_SELECTION_ARG(va, name, type) void name(int team, const UNIT_LIST* units, int value);
DK_ORDERS_QUEUE_SELECTION_BYTE(DK_DECLARE_ORDER_SELECTION_ARG)
DK_ORDERS_QUEUE_SELECTION_ID(DK_DECLARE_ORDER_SELECTION_ARG)
#undef DK_DECLARE_ORDER_SELECTION_ARG
#define DK_DECLARE_ORDER_ID(va, name, type) void name(int team, int value);
DK_ORDERS_QUEUE_ID(DK_DECLARE_ORDER_ID)
#undef DK_DECLARE_ORDER_ID
#define DK_DECLARE_ORDER_LOCATION(va, name, type) void name(int team, int value, int x, int y);
DK_ORDERS_QUEUE_LOCATION(DK_DECLARE_ORDER_LOCATION)
#undef DK_DECLARE_ORDER_LOCATION

void Orders_QueueGlobalClear(int team, int trail);
void Orders_QueueGlobalAddWaypoint(int team, int trail, int action, int x, int y, int delay);
void Orders_QueueChangeGlobalTrail(int team, int trail, const TRAIL* route);
void Orders_QueueExecuteGlobalTrail(int team, const UNIT_LIST* units, int trail, int mode);
void Orders_QueueLocalAddWaypoint(int team, int action, int x, int y, int delay);
void Orders_QueueChangeLocalTrail(int team, const UNIT_LIST* units, const TRAIL* route);
void Orders_QueueExecuteLocalTrail(int team, const UNIT_LIST* units, int mode);
void Orders_QueueRotate(int team, const UNIT_LIST* units, int x, int y, int mode);
void Orders_QueueMove(int team, const UNIT_LIST* units, int x, int y, int mode);
void Orders_QueueFireAtGround(int team, const UNIT_LIST* units, int x, int y, int mode);
void Orders_QueueFireAtUnit(int team, const UNIT_LIST* units, int id, int mode);
void Orders_QueueFireAtBuilding(int team, const UNIT_LIST* units, int id, int mode);
void Orders_QueueSellBuilding(int team, int id);
void Orders_QueueCancelBuilding(int team, int id);
void Orders_QueueMorphIntoUnit(int team, const UNIT_LIST* units, int type, int owner);
void Orders_QueueDisembark(int team, int id, int index);
void Orders_QueueDisembarkBld(int team, int id, int index);
void Orders_QueueGiveCredits(int team, int recipient, int amount);
void Orders_QueueCheckSync(int team);
void Orders_ReportWorldMismatch(int slot, int team, std::uint32_t round,
                                std::uint32_t local_cycle, std::uint32_t remote_cycle,
                                std::uint64_t local_hash, std::uint64_t remote_hash);
bool Orders_HasSyncMismatch();
void Orders_QueueChangeAlly(int team, int recipient, int relation);
void Orders_QueueConstructUnit(int team, int type, BUILDING* building);
void Orders_QueueConstructBuilding(int team, int id, int type, int x, int y);
void Orders_QueueSpy(int team, int unit_id, int building_id, int command, int prerequisite);
void Orders_QueueSetupTransport(int team, const UNIT_LIST* units, int id, int x, int y);
void Orders_QueueGameSpeed(int speed);
void Orders_QueueChangeTacticalAi(int team, int autonomy, int preservation, int tenacity);
void Orders_QueueSaveGame();
void Orders_QueueMultiPlayerQuit(int team, int first, int second);
void Orders_QueuePowerToggle(int team, int building_id);

// Orders_Peek at 004CE650 returns after three bytes; hybrid leaves it native.

} // namespace dk
