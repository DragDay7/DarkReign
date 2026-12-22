#include "ai/ai.h"
#include "audio/syncstr.h"
#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "net/net_round.h"
#include "net/net_session.h"
#include "net/net_slot.h"
#include "sim/ap.h"
#include "sim/build.h"
#include "sim/orders.h"
#include "sim/unitmisc.h"
#include "sim/world_sync.h"
#include "core/random.h"

#include <array>
#include <cstdio>
#include <vector>

namespace {

using namespace dk;

constexpr std::array<int, 5> starts{2, 5, 1, 7, 3};
constexpr std::array<std::uint16_t, 5> ids{101, 201, 202, 203, 204};
enum class Reply { confirm, timeout, mismatch, reentrant, replacement };

struct Fixture {
    std::uint32_t time = UINT32_MAX - 100;
    int polls = 0;
    bool solo = false;
    Reply reply;
    std::vector<std::uint16_t> requested{}, kicked{};
};

Fixture* fixture = nullptr;
int context_token, replacement_token;

void Depart(int slot) {
    NET_SLOT_set_empty(slot);
    NET_ROUND_player_departed(slot, ids[slot], starts[slot]);
}

void Pump() {
    auto& run = *fixture;
    ++run.polls;
    run.time += 1000U;
    if (run.reply == Reply::replacement) {
        net_anet_context() = &replacement_token;
        return;
    }
    if (run.reply == Reply::timeout) return;
    if (run.reply == Reply::reentrant && run.polls == 1) {
        Depart(2);
        NET_ROUND_player_departed(2, ids[2], starts[2]);
    }
    for (int slot = 1; slot < static_cast<int>(ids.size()); ++slot)
        if (NET_SLOT_valid(slot))
            NET_ROUND_note_initial_round(slot, net_round_number() + (run.reply == Reply::mismatch));
}

const net_round_testing::RecoveryIO io{
    +[] { return fixture->time; }, Pump,
    +[](std::uint16_t id) { fixture->requested.push_back(id); },
    +[](std::uint16_t id) {
        fixture->kicked.push_back(id);
        for (int slot = 1; slot < static_cast<int>(ids.size()); ++slot)
            if (id == ids[slot]) Depart(slot);
    },
    +[] { fixture->solo = true; net_multiplayer_active() = 0; },
};

void Start(Fixture& run, int players, bool host = true) {
    fixture = &run;
    Orders_Init();
    SyncStr_Init();
    NET_SLOT_init();
    net_console_is_host() = 1;
    NET_SLOT_console_set_slot(0);
    net_console_player_id() = ids[0];
    ::dk::net_host_id = ids[0];
    for (int i = 0; i < 8; ++i) teams()[i] = {};
    for (int slot = 0; slot < players; ++slot) {
        NET_SLOT_set_type(slot, 1);
        NET_SLOT_set_ID(slot, ids[slot]);
        NET_SLOT_set_start(slot, static_cast<std::int8_t>(starts[slot]));
        teams()[starts[slot]].type = 1;
    }
    net_console_is_host() = host;
    NET_ROUND_init();
    NET_ROUND_ingame();
    net_round_number() = 87;
    net_anet_context() = &context_token;
    net_multiplayer_active() = 1;
}

void Finish() {
    NET_ROUND_done();
    net_anet_context() = nullptr;
    net_multiplayer_active() = 0;
    Orders_Close();
}

std::vector<int> Takeovers() {
    std::vector<int> result;
    for (auto* order = g_primary_orders.head; order; order = order->next)
        if (order->type == 0x3C) result.push_back(order->flags);
    return result;
}

bool Check(bool condition, const char* text) {
    if (!condition) std::fprintf(stderr, "recovery: %s\n", text);
    return condition;
}

} // namespace

bool RecoveryCases(const char* packed) {
    using namespace dk;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
#else
    (void)packed;
#endif
    net_round_testing::SetRecoveryIO(&io);
    bool ok = true;
    {
        Fixture run{.reply = Reply::confirm};
        Start(run, 3);
        NET_ROUND_PAYLOAD payload{};
        payload.bytes[0] = 9;
        NET_ROUND_recv(ids[1], 87, &payload);
        NET_ROUND_recv(ids[1], 88, &payload);
        NET_ROUND_recv(ids[2], 87, &payload);
        SyncStr_Mark();
        SyncStr_UnMark(starts[0]);
        SyncStr_UnMark(starts[2]);
        Depart(1);
        NET_ROUND_player_departed(1, ids[1], starts[1]);
        ok &= Check(!run.solo && run.polls == 1 && run.requested == std::vector{ids[2]} &&
                    Takeovers() == std::vector{starts[1]} && SyncStr_Mark() &&
                    !NET_ROUND_get_recv(1) && !NET_ROUND_get_future(1) &&
                    net_round_incoming()[1].bytes[0] == 0 && NET_ROUND_get_recv(2) &&
                    net_round_incoming()[2].bytes[0] == 9, "untroubled delete, duplicate and outstanding mark");
        SyncStr_UnMark(starts[0]);
        SyncStr_UnMark(starts[2]);
        ok &= Check(SyncStr_Mark(), "later mark ignores departed human");
        Finish();
    }
    {
        Fixture run{.reply = Reply::reentrant};
        Start(run, 5);
        net_round_testing::MarkTroubled(1);
        net_round_testing::MarkTroubled(4);
        Depart(1);
        ok &= Check(!run.solo && run.polls == 1 && run.requested == std::vector{ids[2], ids[3]} &&
                    run.kicked == std::vector{ids[4]} && Takeovers() == std::vector{starts[1], starts[2], starts[4]},
                    "pre-troubled delete, recursive second deletion and manual kick");
        Finish();
    }
    {
        Fixture run{.reply = Reply::timeout};
        Start(run, 3);
        NET_ROUND_note_initial_round(2, 87);
        Depart(1);
        ok &= Check(run.solo && run.polls == 5 && run.requested == std::vector{ids[2]} &&
                    Takeovers() == std::vector{starts[1], starts[2]}, "stale response cannot prevent timeout");
        Finish();
    }
    {
        Fixture run{.reply = Reply::mismatch};
        Start(run, 3);
        Depart(1);
        ok &= Check(run.solo && run.polls == 1 && Takeovers() == std::vector{starts[1], starts[2]},
                    "mismatched active survivor falls back");
        Finish();
    }
    {
        Fixture run{.reply = Reply::confirm};
        Start(run, 2);
        SyncStr_Mark();
        SyncStr_UnMark(starts[0]);
        ok &= Check(!SyncStr_Mark(), "new match resets exclusions");
        Orders_QueueAITakeOver(starts[1]);
        NET_ROUND_pack_orders();
        ok &= Check(Takeovers().empty(), "outgoing consumed takeover fixture");
        Depart(1);
        ok &= Check(run.solo && !run.polls && run.requested.empty() &&
                    Takeovers() == std::vector{starts[1]} && Orders_OrdersQueued() == 1,
                    "two-player immediate solo restores an in-flight takeover");
        Finish();
    }
    {
        Fixture run{.reply = Reply::confirm};
        Start(run, 3, false);
        Depart(1);
        ok &= Check(!run.solo && !run.polls && run.requested.empty() && Takeovers().empty(),
                    "nonhost deletion does not enqueue a takeover");
        Finish();
    }
    {
        Fixture run{.reply = Reply::replacement};
        Start(run, 3);
        Depart(1);
        ok &= Check(!run.solo && run.polls == 1 && Takeovers().empty() &&
                    net_anet_context() == &replacement_token, "replacement context untouched");
        Finish();
    }
    {
        NET_SESSION_init();
        NET_SESSION_current_change();
        const NET_SESSION_PLAYER_PACKET unknown{555, {}, {}, "Unknown"};
        NET_SESSION_player_del(&unknown);
        ok &= Check(!NET_SESSION_current_change(), "unknown player deletion is a no-op");
        NET_SESSION_done();
    }
    net_round_testing::SetRecoveryIO(nullptr);
    return ok;
}

bool TakeoverCases(const char* packed) {
    using namespace dk;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
#else
    (void)packed;
#endif
    const auto run = [](bool extra, world_sync::Summary& sealed) {
        constexpr int local = 2, remote = 5;
        g_viewing_team = local;
        net_multiplayer_active() = 1;
        for (auto& team : teams()) team = {};
        teams()[local].type = teams()[remote].type = 1;
        teams()[local].credits = 670;
        teams()[remote].credits = 780;
        map_width() = map_height() = 24;
        timer_cycles() = 0;
        Random_SyncInit(0);
        Orders_Init();
        SyncStr_Init();
        Units_InitConstructQueues();
        primary_production_queue = 1;
        AP_Init();
        BUILDING_TYPE maker_type{};
        UNIT_TYPE product{};
        BUILDING makers[3]{};
        OVERLAY overlays[2]{};
        DISPLAY_ELEMENT elements[3]{};
        for (int i = 0; i < 3; ++i) {
            auto& building = makers[i];
            building.type = &maker_type;
            building.id = 10 + i;
            building.team = i < 2 ? local : remote;
            building.product = &product;
            building.category = i == 1 ? 0 : 6;
            building.action_remaining_ticks = building.action_total_ticks = 40;
            building.production_words[1] = UINT32_MAX;
            for (auto& occupant : building.occupants) occupant.id = -1;
            building.service_unit.id = -1;
            if (i < 2) building.next = &makers[i + 1];
        }
        for (int i = 0; i < 2; ++i) {
            overlays[i].element = &elements[i];
            makers[2].overlays[i] = &overlays[i];
        }
        makers[0].team_next = &makers[1];
        makers[1].team_previous = &makers[0];
        teams()[local].building_head = &makers[0];
        teams()[remote].building_head = &makers[2];
        building_head() = &makers[0];
        Build_PauseConstruction(&makers[0]);
        UNIT unit{};
        PART part{};
        unit.id = 30;
        unit.team = remote;
        unit.category = 2;
        unit.type = &product;
        unit.primary_part = &part;
        unit.flags = 0x10U; // No stop-animation transition in this fixture.
        unit.movement_order = 4;
        unit.current_order.kind = 2;
        unit.service_building.id = -1;
        unit.pickup_building.id = -1;
        part.owner = &unit;
        part.element = &elements[2];
        teams()[remote].unit_heads_by_category[2] = &unit;
        AI_Init();
        bool ok = Check(Units_AddToConstructQueue(4, -1) &&
                        Units_AddToConstructQueue(4, makers[0].id) &&
                        Units_AddToConstructQueue(7, makers[1].id) &&
                        Units_AddToConstructQueue(4, makers[1].id) &&
                        (!extra || Units_AddToConstructQueue(9, -1)), "fixture queue entries");
        AP_PauseConstructQueue(&makers[1], 7);
        world_sync::Begin(2, true);
        world_sync::Summary initial{};
        ok &= world_sync::SealRound(2, initial);
        Orders_Add(&order_queue(), Orders_AllocOrder(0x3C, 0, remote));
        ok &= Check(Orders_InterpretOrder() && AI_IsEnabled(remote) &&
                    strategy_map()->teams[remote]->balances[0] == teams()[remote].credits &&
                    strategy_map()->teams[remote]->spending == 0 && teams()[remote].type == 2 &&
                    makers[2].category == 0 && makers[2].action_remaining_ticks == 0 &&
                    unit.movement_order == 0 && unit.current_order.kind == 0 && unit.behavior[0] == 1,
                    "remote role, balances, builder cancellation and unit stop");
        world_sync::Observe(world_sync::Stage::dispatch);
        ok &= world_sync::SealRound(3, sealed);
        if (!world_sync::Healthy()) std::fprintf(stderr, "takeover observer: %s\n", world_sync::LastError().c_str());
        world_sync::End();
        constexpr int expected[][2]{{4, -1}, {4, 10}, {7, 11}, {4, 11}, {9, -1}};
        for (int i = 0; i < 4 + extra; ++i) {
            int type = 0, building = 0;
            ok &= Check(Units_ReadConstructQueueEntry(i, type, building) &&
                        type == expected[i][0] && building == expected[i][1], "local FIFO");
        }
        ok &= Check(Units_NumberOnConstructQueue(4) == 3 && Units_NumberOnConstructQueue(7) == 1 &&
                    Build_IsPaused(&makers[0]) && AP_IsConstructQueuePaused(&makers[1], 7) &&
                    makers[0].action_remaining_ticks == 40, "local pause flags and production");
        ok &= Check(Units_AddToConstructQueue(4, makers[2].id), "remote explicit entry fixture");
        Units_DeleteBuildingFromConstructQueue(&makers[2]);
        ok &= Check(!Units_NumberOnConstructQueueForBuilding(4, makers[2].id) &&
                    Units_NumberOnConstructQueueForBuilding(4, -1) == 1 &&
                    Units_NumberOnConstructQueue(4) == 3, "building-ID cleanup is specific");
        makers[0].overlays[0] = &overlays[0];
        makers[0].overlays[1] = &overlays[1];
        Orders_Add(&order_queue(), Orders_AllocOrder(0x3C, 0, local));
        ok &= Check(Orders_InterpretOrder() && AI_IsEnabled(local) &&
                    !Units_NumberOnConstructQueue(4) && !Units_NumberOnConstructQueue(7) &&
                    !Units_NumberOnConstructQueue(9), "local takeover clears its queue");
        AP_Close();
        AI_Close();
        Orders_Close();
        building_head() = nullptr;
        teams()[local] = teams()[remote] = {};
        net_multiplayer_active() = 0;
        return ok;
    };
    world_sync::Summary a{}, b{};
    return run(false, a) && run(true, b) && Check(a.hash == b.hash, "local-only queues changed replay digest");
}
