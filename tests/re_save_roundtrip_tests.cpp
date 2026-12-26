#include "re_test_original_data.h"

#include "save/save_archive.h"
#include "ai/ai_match.h"
#include "ai/ai.h"
#include "core/genllist.h"
#include "sim/orders.h"
#include "world/path.h"
#include "world/region.h"
#include "world/seemap.h"
#include "render/swave.h"
#include "render/vortex.h"
#include "io/cfile.h"
#include "core/dk_globals.h"
#include "platform/dk_platform.h"
#include "render/expl.h"
#include "world/fog.h"
#include "save/save.h"
#include "save/saveblk.h"
#include "save/saveget.h"
#include "save/saveptr.h"
#include "sim/schedule.h"
#include "ai/aibuild.h"
#include "render/sortdisp.h"
#include "sim/unitlist.h"
#include "sim/unitmisc.h"
#include "sim/prereq.h"
#include "sim/weapon.h"
#include "world/mapgrid.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#include <unistd.h>
#endif

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

#define CHECK(expression) do { \
    if (!(expression)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); std::abort(); } \
} while (false)

std::string save_path(const char* label) {
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    return std::string("re-save-") + label + "-" + std::to_string(pid) + ".sav";
}

enum Tag : std::uint32_t { unit = 1, building, order };

struct Unit;
struct Building { std::string name; Unit* occupant; };
struct Order { std::uint8_t command; Unit* target; Order* next; };
struct Unit { std::int32_t hp; float speed; Building* home; Order* orders; };

void round_trip() {
    std::array<Unit, 2> units{};
    Building home{"Command", &units[1]};
    std::array<Order, 2> orders{{{5, &units[1], &orders[1]}, {2, nullptr, nullptr}}};
    units = {{{-10, 1.25F, &home, orders.data()}, {200, -0.0F, &home, nullptr}}};
    dk::SaveWriter writer(0x04030201);
    CHECK(writer.register_object(unit, &units[0]) == 1);
    CHECK(writer.register_object(unit, &units[1]) == 2);
    CHECK(writer.register_object(building, &home) == 3);
    CHECK(writer.register_object(order, &orders[0]) == 4);
    CHECK(writer.register_object(order, &orders[1]) == 5);
    CHECK(writer.register_object(unit, &units[0]) == 1);

    for (const auto& entry : units) {
        writer.write_u32(unit);
        writer.write_u32(writer.register_object(unit, &entry));
        writer.write_i32(entry.hp);
        writer.write_f32(entry.speed);
        writer.write_ref(entry.home);
        writer.write_ref(entry.orders);
    }
    writer.write_u32(building);
    writer.write_u32(writer.register_object(building, &home));
    writer.write_string(home.name);
    writer.write_ref(home.occupant);
    for (const auto& entry : orders) {
        writer.write_u32(order);
        writer.write_u32(writer.register_object(order, &entry));
        writer.write_u8(entry.command);
        writer.write_ref(entry.target);
        writer.write_ref(entry.next);
    }
    const std::array prefix{
        std::byte{0x44}, std::byte{0x52}, std::byte{0x53}, std::byte{0x56},
        std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4},
        std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{0xF6}, std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}
    };
    CHECK(writer.good() && writer.bytes().size() == 117);
    CHECK(std::ranges::equal(prefix, writer.bytes().first(prefix.size())));

    std::array<Unit, 2> restored_units{};
    Building restored_home{};
    std::array<Order, 2> restored_orders{};
    dk::SaveReader reader(writer.bytes());
    CHECK(reader.good() && reader.edition_flags() == 0x04030201);
    for (auto& entry : restored_units) {
        CHECK(reader.read_u32() == unit);
        CHECK(reader.register_object(unit, reader.read_u32(), &entry));
        entry.hp = reader.read_i32();
        entry.speed = reader.read_f32();
        reader.read_ref(entry.home, building);
        reader.read_ref(entry.orders, order);
    }
    CHECK(reader.read_u32() == building);
    CHECK(reader.register_object(building, reader.read_u32(), &restored_home));
    restored_home.name = reader.read_string();
    reader.read_ref(restored_home.occupant, unit);
    for (auto& entry : restored_orders) {
        CHECK(reader.read_u32() == order);
        CHECK(reader.register_object(order, reader.read_u32(), &entry));
        entry.command = reader.read_u8();
        reader.read_ref(entry.target, unit);
        reader.read_ref(entry.next, order);
    }
    CHECK(reader.at_end());
    CHECK(!restored_units[0].home && !restored_orders[0].next);
    CHECK(reader.resolve_refs());
    for (std::size_t index = 0; index < units.size(); ++index) {
        CHECK(units[index].hp == restored_units[index].hp);
        CHECK(std::bit_cast<std::uint32_t>(units[index].speed) ==
              std::bit_cast<std::uint32_t>(restored_units[index].speed));
        CHECK(restored_units[index].home == &restored_home);
        CHECK(orders[index].command == restored_orders[index].command);
    }
    CHECK(restored_units[0].orders == &restored_orders[0]);
    CHECK(!restored_units[1].orders);
    CHECK(restored_home.name == home.name && restored_home.occupant == &restored_units[1]);
    CHECK(restored_orders[0].target == &restored_units[1] && restored_orders[0].next == &restored_orders[1]);
    CHECK(!restored_orders[1].target && !restored_orders[1].next);
}

void rejects_bad_data() {
    dk::SaveWriter writer(0);
    Unit first{}, second{};
    CHECK(writer.register_object(unit, &first) == 1);
    CHECK(writer.register_object(unit, &second) == 2);
    writer.write_ref(&first);
    writer.write_ref(&second);

    auto* a = &second;
    auto* b = &first;
    dk::SaveReader reader(writer.bytes());
    reader.read_ref(a, unit);
    reader.read_ref(b, unit);
    CHECK(reader.register_object(unit, 1, &first));
    CHECK(reader.register_object(building, 2, &second));
    CHECK(!reader.resolve_refs() && a == &second && b == &first);

    dk::SaveReader truncated(writer.bytes().first(writer.bytes().size() - 1));
    truncated.read_ref(a);
    truncated.read_ref(b);
    CHECK(!truncated.good() && !truncated.resolve_refs());

    dk::SaveReader duplicate(writer.bytes());
    CHECK(duplicate.register_object(unit, 1, &first));
    CHECK(!duplicate.register_object(unit, 1, &second));

    dk::SaveReader wrong_type(writer.bytes());
    Building wrong{};
    wrong_type.read_ref(a);
    CHECK(wrong_type.register_object(unit, 1, &wrong));
    CHECK(!wrong_type.resolve_refs());

    dk::SaveReader missing(writer.bytes());
    missing.read_ref(a);
    CHECK(!missing.resolve_refs());

    auto bad_header = std::vector<std::byte>(writer.bytes().begin(), writer.bytes().end());
    bad_header[4] = std::byte{2};
    CHECK(!dk::SaveReader(bad_header).good());
    bad_header[0] = std::byte{};
    bad_header[4] = std::byte{1};
    CHECK(!dk::SaveReader(bad_header).good());

    dk::SaveWriter unregistered(0);
    unregistered.write_ref(&first);
    CHECK(!unregistered.good());
}

void embedded_object_round_trip() {
    struct Container { int value; };
    constexpr std::uint32_t container_tag = 4;
    constexpr std::uint32_t value_tag = 5;
    Container container{42};
    dk::SaveWriter writer(0);
    CHECK(writer.register_object(container_tag, &container) == 1);
    CHECK(writer.register_object(value_tag, &container.value) == 2);
    writer.write_ref(&container);
    writer.write_ref(&container.value);
    writer.write_i32(container.value);
    CHECK(writer.good());

    dk::SaveReader reader(writer.bytes());
    Container restored{};
    const Container* outer{};
    const int* inner{};
    reader.read_ref(outer, container_tag);
    reader.read_ref(inner, value_tag);
    CHECK(reader.register_object(container_tag, 1, &restored));
    CHECK(reader.register_object(value_tag, 2, &restored.value));
    restored.value = reader.read_i32();
    CHECK(reader.at_end() && reader.resolve_refs());
    CHECK(outer == &restored && inner == &restored.value && *inner == 42);
}

void shell_progress_round_trip() {
    const auto path = save_path("progress");
    dk::shell_progress = {};
    dk::shell_progress.progress_only = 1;
    dk::shell_progress.mission_unlocked = 203;
    dk::shell_progress.campaign_completion[2] = 45;
    dk::shell_progress.teams[3].scores[1] = -12;
    std::memcpy(dk::shell_progress.scenario_title, "Campaign", sizeof("Campaign"));
    std::memcpy(dk::shell_progress.teams[3].team_name, "Freedom", sizeof("Freedom"));
    dk::set_campaign_mode_word(1);
    std::memcpy(dk::scenario_paths.name, "MISSION", sizeof("MISSION"));

    auto* file = dk::Cfile_Construct();
    CHECK(file && dk::Cfile_Create(file, path.c_str(), 0));
    CHECK(dk::Save_WriteHeader(file, 1));
    CHECK(dk::Cfile_Close(file));
    dk::Cfile_Destruct(file);
    {
        std::ifstream input(path, std::ios::binary);
        std::array<char, 12> header{};
        CHECK(input.read(header.data(), header.size()));
        CHECK(std::string_view(header.data(), 4) == "DRSV");
        CHECK(header[4] == 1 && header[8] == 1);
    }

    dk::ShellProgressState restored{};
    CHECK(dk::Save_ReadShellInfo(path.c_str(), &restored) == 0);
    CHECK(dk::Save_GameExpansion() && dk::Save_GameType() == 0);
    CHECK(std::string_view(dk::Save_ScenarioName()) == "MISSION");
    CHECK(restored.progress_only == 1 && restored.scenario_mode == 0xEB);
    CHECK(restored.mission_unlocked == 203 && restored.campaign_completion[2] == 45);
    CHECK(restored.teams[3].scores[1] == -12);
    CHECK(std::string_view(restored.scenario_title) == "Campaign");
    CHECK(std::string_view(restored.teams[3].team_name) == "Freedom");
    CHECK(dk::Save_IsGameShellOnly(path.c_str()) == 1);
    CHECK(std::remove(path.c_str()) == 0);
}

void ai_match_round_trip() {
    dk::AiMatchSaveState state{};
    state.damage_rates[0] = 1.25F;
    state.base_strengths[199] = -3.0F;
    state.weighted_rates[8][199] = 19.5F;
    state.weighted_bases[0][17] = -0.0F;
    dk::AI_ApplyMatchState(state);
    dk::SaveWriter writer(0);
    dk::AI_WriteMatchState(writer);
    CHECK(writer.good() && writer.bytes().size() == 16012);
    dk::SaveReader reader(writer.bytes());
    dk::AiMatchSaveState restored{};
    CHECK(dk::AI_ReadMatchState(reader, restored) && reader.at_end());
    CHECK(restored.damage_rates[0] == 1.25F);
    CHECK(restored.base_strengths[199] == -3.0F);
    CHECK(restored.weighted_rates[8][199] == 19.5F);
    CHECK(std::bit_cast<std::uint32_t>(restored.weighted_bases[0][17]) == 0x80000000U);
}

void region_round_trip() {
    dk::Region_Init();
    dk::REGION state{};
    state.id = 7;
    state.x = -24;
    state.right_or_radius = 48;
    state.bottom = 96;
    state.damage_received[8] = 123;
    CHECK(dk::Region_Add(&state));
    state.id = 19;
    state.type = 1;
    state.damage_received[8] = -9;
    CHECK(dk::Region_Add(&state));
    dk::GLL_Last(dk::region_entries);

    dk::SaveWriter writer(0);
    CHECK(dk::Region_WriteArchive(writer, *dk::region_entries));
    CHECK(writer.bytes().size() == 140);
    dk::SaveReader reader(writer.bytes());
    auto restored = dk::Region_ReadArchive(reader);
    CHECK(restored && reader.at_end());
    dk::Region_Shutdown();
    CHECK(restored->count == 2 && restored->position == 2 && restored->current == restored->tail);
    CHECK(restored->head->next == restored->tail && restored->tail->previous == restored->head);
    const auto& first = *static_cast<const dk::REGION*>(restored->head->data);
    const auto& second = *static_cast<const dk::REGION*>(restored->tail->data);
    CHECK(first.id == 7 && first.x == -24 && first.bottom == 96 && first.damage_received[8] == 123);
    CHECK(second.id == 19 && second.type == 1 && second.damage_received[8] == -9);

    dk::SaveReader truncated(writer.bytes().first(writer.bytes().size() - 1));
    CHECK(!dk::Region_ReadArchive(truncated));
}

void bytemap_graph_round_trip() {
    dk::Seemap_Init();
    std::array<dk::SEEMAP, 5> sweeps{};
    for (auto& sweep : sweeps) CHECK(dk::Seemap_Get(&sweep) == &sweep);
    auto* newest = sweeps[4].slots[0].map;
    auto* oldest = sweeps[0].slots[0].map;
    CHECK(newest != oldest && newest->previous == oldest && oldest->next == newest);
    newest->cells[11] = 3;
    oldest->cells[17] = 128;
    dk::SaveWriter writer(0);
    CHECK(dk::Seemap_WriteArchive(writer));
    for (auto& sweep : sweeps) dk::Seemap_Unget(&sweep);

    dk::SaveReader reader(writer.bytes());
    dk::BytemapSaveState restored;
    CHECK(dk::Seemap_ReadArchive(reader, restored));
    CHECK(restored.count == 2 && restored.next_id == 2);
    CHECK(restored.head && !restored.head->next && restored.head->id == 1);
    CHECK(restored.head->used == 3 && restored.head->cells[11] == 3);
    const auto* previous = restored.head->previous;
    CHECK(previous && !previous->previous && previous->next == restored.head.get() && previous->id == 0);
    CHECK(previous->used == 255 && previous->cells[17] == 128);

    std::vector<std::byte> detached(writer.bytes().begin(), writer.bytes().end());
    detached[20] = std::byte{}; // Null out the root ID, leaving the records unreachable.
    dk::SaveReader invalid(detached);
    dk::BytemapSaveState rejected;
    CHECK(!dk::Seemap_ReadArchive(invalid, rejected) && !rejected.head);
}

void vortex_round_trip() {
    dk::PROJECTILE projectile{};
    projectile.id = 17;
    dk::projectile_head() = &projectile;
    dk::VortexSaveState state;
    state.position = 1;
    state.entries.push_back({17, -48, 96, 123, 1.25F, 2.0F, 3.0F, 0.5F});
    CHECK(dk::VORTEX_ApplyArchive(state));
    dk::SaveWriter writer(0);
    CHECK(dk::VORTEX_WriteArchive(writer));
    dk::VORTEX_ClearArchiveState();

    dk::SaveReader reader(writer.bytes());
    dk::VortexSaveState decoded;
    CHECK(dk::VORTEX_ReadArchive(reader, decoded));
    CHECK(decoded.position == 1 && decoded.entries.size() == 1);
    dk::PROJECTILE reallocated{};
    reallocated.id = 17;
    dk::projectile_head() = &reallocated;
    CHECK(dk::VORTEX_ApplyArchive(decoded));
    CHECK(dk::active_vortices->current == dk::active_vortices->head);
    dk::SaveWriter reencoded(0);
    CHECK(dk::VORTEX_WriteArchive(reencoded));
    CHECK(std::ranges::equal(reencoded.bytes(), writer.bytes()));
    decoded.entries.front().projectile_id = 18;
    CHECK(!dk::VORTEX_ApplyArchive(decoded));
    CHECK(dk::active_vortices->count == 1);
    dk::GLL_Destroy(dk::active_vortices, dk::VORTEX_free);
    dk::active_vortices = nullptr;
    dk::projectile_head() = nullptr;
}

void shock_wave_round_trip() {
    dk::PROJECTILE projectile{};
    projectile.id = 11;
    dk::projectile_head() = &projectile;
    dk::ShockWaveSaveState state;
    state.waves.push_back({11, -0.0, 7, 101, 202, -1, 23, 24, -25, 1, {{101, 202, 13, -2}}});
    CHECK(dk::Swaves_ApplyArchive(state));
    dk::SaveWriter writer(0);
    CHECK(dk::Swaves_WriteArchive(writer));
    dk::Swaves_ClearArchiveState();
    dk::SaveReader reader(writer.bytes());
    dk::ShockWaveSaveState restored;
    CHECK(dk::Swaves_ReadArchive(reader, restored));
    CHECK(restored.waves.size() == 1 && restored.waves.front().nodes.size() == 1);
    CHECK(std::bit_cast<std::uint64_t>(restored.waves.front().angle) == 0x8000000000000000ULL);
    CHECK(restored.waves.front().nodes.front().lane == -2);
    CHECK(dk::Swaves_ApplyArchive(restored));
    dk::SaveWriter round_trip(0);
    CHECK(dk::Swaves_WriteArchive(round_trip));
    CHECK(std::ranges::equal(round_trip.bytes(), writer.bytes()));
    dk::Swaves_ClearArchiveState();
    dk::projectile_head() = nullptr;
}

void order_queue_round_trip() {
    CHECK(dk::Orders_Init());
    dk::OrderSaveState state;
    state.queues[0].push_back({1, 12, 3, {}, {41, 58}});
    state.queues[0].push_back({7, 2, 3, {211, 47}, {}});
    CHECK(dk::Orders_ApplyArchive(state));
    dk::OrderSaveState captured;
    CHECK(dk::Orders_CaptureArchive(captured));
    dk::SaveWriter writer(0);
    CHECK(dk::Orders_WriteArchive(writer, captured));
    dk::Orders_Close();

    dk::SaveReader reader(writer.bytes());
    dk::OrderSaveState restored;
    CHECK(dk::Orders_ReadArchive(reader, restored));
    CHECK(dk::Orders_Init() && dk::Orders_ApplyArchive(restored));
    const auto& queue = dk::g_primary_orders;
    CHECK(queue.count == 2 && queue.head->next == queue.tail && !queue.tail->next);
    CHECK(queue.head->type == 1 && queue.head->flags == 3);
    const auto& selected = queue.head->selected_units;
    CHECK(selected.count == 2 && selected.head->handle.id == 41 && selected.tail->handle.id == 58);
    CHECK(queue.tail->command == 2 && queue.tail->payload[0] == 211 && queue.tail->payload[1] == 47);
    dk::Orders_Close();
}

void order_selection_resynchronizes() {
    constexpr int team = 3;
    constexpr int id = 41;
    dk::UNIT unit{};
    unit.id = id;
    dk::UNIT_LIST selected{};
    dk::Units_ListAppend(&selected, &unit, id);
    CHECK(dk::Orders_Init());

    dk::OrderSaveState stale;
    stale.previous = {id};
    const auto& pending = dk::g_primary_orders;
    const auto check_repair = [&](int prior_pending = 0) {
        CHECK(pending.count == prior_pending + 2);
        auto* clear = pending.head;
        for (int i = 0; i < prior_pending; ++i) clear = clear->next;
        CHECK(clear->type == 0 && clear->flags == team);
        CHECK(clear->next == pending.tail && !pending.tail->next);
        CHECK(pending.tail->type == 1 && pending.tail->flags == team);
        const auto& added = pending.tail->selected_units;
        CHECK(added.count == 1 && added.head->handle.id == id);
    };
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    check_repair();
    dk::Orders_UpdateSelected(team, &selected);
    CHECK(pending.count == 2);

    stale.cycle[team] = {id};
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    CHECK(pending.count == 0);
    stale.cycle[team].clear();

    stale.queues[1].push_back({1, 12, team, {}, {id}});
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    CHECK(pending.count == 0);

    stale.queues[1].front().flags = team + 1;
    stale.queues[0].push_back({7, 2, team, {}, {}});
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    check_repair(1);

    stale.queues[0].clear();
    stale.queues[1].clear();
    stale.cycle[team] = {id};
    stale.queues[0].push_back({0, 0, team, {}, {}});
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    check_repair(1);

    stale.cycle[team].clear();
    stale.queues[0].clear();
    stale.queues[1].push_back({1, 12, team, {}, {id + 1}});
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    check_repair();

    // The pending clear/add must replace the wrong selection from the execution queue.
    stale.queues[0].push_back({0, 0, team, {}, {}});
    stale.queues[0].push_back({1, 12, team, {}, {id}});
    CHECK(dk::Orders_ApplyArchive(stale));
    dk::Orders_UpdateSelected(team, &selected);
    CHECK(pending.count == 2);

    dk::Orders_Close();
    dk::Units_ListClose(&selected);
}

void projectile_round_trip() {
    std::uint64_t initial_type{}, reloaded_type{};
    auto* a = static_cast<dk::PROJECTILE*>(dk::dk_calloc(1, sizeof(dk::PROJECTILE)));
    auto* b = static_cast<dk::PROJECTILE*>(dk::dk_calloc(1, sizeof(dk::PROJECTILE)));
    CHECK(a && b);
    auto* type = reinterpret_cast<dk::WEAPON_TYPE*>(&initial_type);
    a->id = 41;
    a->type = type;
    a->target.kind = 1;
    a->target.position = {14, 12};
    a->impact_x = 1.25F;
    a->animation.frame = 2;
    a->animation.finished = 1;
    a->next = b;
    b->id = 42;
    b->type = type;
    b->previous = a;
    dk::projectile_head() = a;

    dk::SaveBlock_Init();
    dk::Save_Block_(3, type, 0x27, sizeof(initial_type));
    dk::SaveBlock_AssignIds();
    dk::SaveWriter writer(0);
    CHECK(dk::Projectile_WriteArchive(writer));
    const auto type_id = dk::SaveBlock_FirstGlobal()->id;
    dk::SaveBlock_Shutdown();

    dk::SaveReader reader(writer.bytes());
    dk::ProjectileArchive archive;
    CHECK(dk::Projectile_ReadArchive(reader, archive));
    CHECK(archive.projectiles.size() == 2);
    dk::SaveBlock_Init();
    auto* node = dk::SaveBlock_NodeNew();
    node->descriptor = 0x02700008;
    node->id = type_id;
    node->address = &reloaded_type;
    dk::SaveBlock_NodeAddId(node);
    CHECK(dk::Projectile_ApplyArchive(archive));
    dk::SaveBlock_Shutdown();
    const auto* restored = dk::projectile_head();
    CHECK(restored && restored->id == 41 && restored->impact_x == 1.25F);
    CHECK(restored->type == reinterpret_cast<dk::WEAPON_TYPE*>(&reloaded_type));
    CHECK(restored->animation.frame == 2 && restored->animation.finished == 1);
    CHECK(restored->target.kind == 1 && restored->target.position.x == 14 && restored->target.position.y == 12);
    CHECK(restored->next && restored->next->id == 42 && restored->next->previous == restored);
    CHECK(!restored->previous && !restored->next->next);
    CHECK(dk::Projectile_ApplyArchive({}) && !dk::projectile_head());
}

void linked_records_round_trip() {
    dk::PathBlock first{}, second{};
    first.next = &second;
    second.previous = &first;
    second.steps[31] = 7;
    dk::WAYPOINT waypoint{2, 15, 20, 12, nullptr, nullptr};
    dk::TRAIL trail{&waypoint, &waypoint};
    dk::UNIT unit{};
    unit.id = 41;
    dk::UNIT_LIST_NODE selected{{&unit, 41}, nullptr};
    dk::DISPLAY_ELEMENT element{};
    element.x = 24;
    element.flags = 17;
    element.connected_next = &element;
    dk::DISPLAY_ELEMENT* buckets[dk::display_bucket_count]{};
    buckets[7] = &element;
    dk::GLL_NODE id_node{nullptr, nullptr, reinterpret_cast<void*>(std::intptr_t{-3})};
    dk::GLL id_list{&id_node, &id_node, &id_node, 1, 1};
    dk::REGION region{};
    dk::GLL_NODE region_node{nullptr, nullptr, &region};
    dk::GLL region_list{&region_node, &region_node, &region_node, 1, 1};
    dk::C_LIST_CELL first_cell{&unit, nullptr, nullptr};
    dk::C_LIST_CELL second_cell{nullptr, nullptr, &first_cell};
    first_cell.next = &second_cell;
    dk::C_LINKED_LIST cached{1, &second_cell, 2, &first_cell, &second_cell};
    dk::C_LIST_CELL force_cell{reinterpret_cast<void*>(std::intptr_t{41}), nullptr, nullptr};
    dk::SPECIAL_FORCES force{4, {0, &force_cell, 1, &force_cell, &force_cell}, 2, 1, {12, 24, 48}};
    dk::STRATEGY_MAP strategy{};
    strategy.field_0x24 = 4;
    strategy.field_0x28 = 5;
    dk::END_CONDITION condition{};
    condition.arguments[2] = 50;
    std::strcpy(condition.description, "Condition");
    char prerequisite_name[] = "power";
    dk::END_CRITERIA build_item{};
    build_item.kind = 5;
    build_item.region = &region;
    build_item.name = prerequisite_name;
    build_item.arguments[4] = 2;
    dk::GLL_NODE criterion_node{nullptr, nullptr, &build_item};
    dk::GLL criteria_list{&criterion_node, &criterion_node, &criterion_node, 1, 1};
    dk::END_CRITERIA conjunction{};
    conjunction.kind = 1;
    conjunction.list = &criteria_list;
    dk::END_CRITERIA negation{};
    negation.kind = 2;
    negation.child = &conjunction;
    condition.criteria = &negation;
    dk::GLL_NODE condition_node{nullptr, nullptr, &condition};
    dk::GLL conditions{&condition_node, &condition_node, &condition_node, 1, 1};
    std::int32_t alliances[8]{-1, 1, 0, 0, 1};
    dk::END_STATE state{};
    state.conditions = &conditions;
    dk::EndRegionPriority priority{&region, 6, 12, 24, 48};
    dk::GLL_NODE priority_node{nullptr, nullptr, &priority};
    dk::GLL priorities{&priority_node, &priority_node, &priority_node, 1, 1};
    dk::EndActionPair flag{3, 1};
    dk::GLL_NODE flag_node{nullptr, nullptr, &flag};
    dk::GLL flags{&flag_node, &flag_node, &flag_node, 1, 1};
    dk::EndForceRequirement requirement{4, "Scout", nullptr, 2};
    dk::GLL_NODE requirement_node{nullptr, nullptr, &requirement};
    dk::GLL requirements{&requirement_node, &requirement_node, &requirement_node, 1, 1};
    char message[64] = "Ready";
    dk::GLL_NODE message_node{nullptr, nullptr, message};
    dk::GLL messages{&message_node, &message_node, &message_node, 1, 1};
    state.action_lists[0] = &priorities;
    state.action_lists[1] = &flags;
    state.action_lists[2] = &requirements;
    state.action_lists[4] = &id_list;
    state.action_lists[7] = &messages;
    state.stop_messages = 1;
    state.allocated_data = alliances;
    std::strcpy(state.aip_name, "test.aip");
    dk::GLL_NODE state_node{nullptr, nullptr, &state};
    dk::GLL states{&state_node, &state_node, &state_node, 1, 1};
    char description[] = "Mission";
    dk::END_TREE tree{&states, 1, 20, 200, description};
    auto* tree_root = &tree;

    const auto path = save_path("linked");
    auto* file = dk::Cfile_Construct();
    CHECK(file && dk::Cfile_Create(file, path.c_str(), 0));
    dk::SavePtr_Init();
    dk::SaveBlock_Init();
    dk::Save_Block_(3, &unit, 0x20, sizeof(unit));
    dk::Save_Block_(3, &region, 0x5A, sizeof(region));
    dk::Save_Block_(0, &first, 0x2B, sizeof(first));
    dk::Save_Block_(0, &second, 0x2B, sizeof(second));
    dk::Save_Block_(0, &waypoint, 0x26, sizeof(waypoint));
    dk::Save_Block_(0, &trail, 0x1F, sizeof(trail));
    dk::Save_Block_(0, &selected, 0x23, sizeof(selected));
    dk::Save_Block_(0, &element, 0x0B, sizeof(element));
    dk::Save_Block_(0, &region_list, 0x92, sizeof(region_list));
    dk::Save_Block_(0, &region_node, 0x93, sizeof(region_node));
    dk::Save_Block_(0, &cached, 0x6F, sizeof(cached));
    dk::Save_GetUnitList(cached.head);
    dk::Save_Block_(0, &force, 0x84, sizeof(force));
    dk::Save_GetCLLDataNodes(force.units.head);
    dk::Save_Block_(0, &strategy, 0x8B, sizeof(strategy));
    dk::Save_GetConditionTree(&tree_root);
    dk::Save_Block_(1, buckets, dk::display_bucket_save_tag, sizeof(buckets));
    dk::SaveBlock_AssignIds();
    const auto path_id = dk::SaveBlock_ReferenceID(&first);
    const auto waypoint_id = dk::SaveBlock_ReferenceID(&waypoint);
    const auto trail_id = dk::SaveBlock_ReferenceID(&trail);
    const auto selected_id = dk::SaveBlock_ReferenceID(&selected);
    const auto element_id = dk::SaveBlock_ReferenceID(&element);
    const auto list_id = dk::SaveBlock_ReferenceID(&id_list);
    const auto regions_id = dk::SaveBlock_ReferenceID(&region_list);
    const auto cached_id = dk::SaveBlock_ReferenceID(&cached);
    const auto force_id = dk::SaveBlock_ReferenceID(&force);
    const auto strategy_id = dk::SaveBlock_ReferenceID(&strategy);
    const auto state_id = dk::SaveBlock_ReferenceID(&state);
    CHECK(dk::SaveBlock_ReferenceID(&unit) == 1 && dk::SaveBlock_ReferenceID(&region) == 2);
    CHECK(dk::SaveBlock_ReferenceID(&tree_root) == 3);
    CHECK(path_id == 5 && dk::SaveBlock_ReferenceID(&second) == 6 && state_id > path_id);
    CHECK(dk::Save_WriteBlockList(file));
    CHECK(first.next == &second && second.previous == &first);
    dk::SaveBlock_Shutdown();
    dk::SavePtr_Shutdown();
    CHECK(dk::Cfile_Close(file));

    CHECK(dk::Cfile_Open(file, path.c_str()));
    dk::SavePtr_Init();
    dk::SaveBlock_Init();
    dk::UNIT reloaded_unit{};
    reloaded_unit.id = unit.id;
    constexpr unsigned skip_pointer_capture = 4;
    const auto previous_mode = dk::save_mode();
    dk::save_mode() |= skip_pointer_capture;
    dk::Save_Block_(3, &reloaded_unit, 0x20, sizeof(reloaded_unit));
    dk::REGION reloaded_region{};
    dk::Save_Block_(3, &reloaded_region, 0x5A, sizeof(reloaded_region));
    dk::END_TREE* restored_tree{};
    dk::Save_GetConditionTree(&restored_tree);
    dk::DISPLAY_ELEMENT* restored_buckets[dk::display_bucket_count]{};
    dk::Save_Block_(1, restored_buckets, dk::display_bucket_save_tag, sizeof(restored_buckets));
    dk::save_mode() = previous_mode;
    CHECK(dk::Save_ReadBlockList(file));
    const auto* restored = static_cast<dk::PathBlock*>(dk::SaveBlock_ResolveReference(path_id, 0x2B));
    const auto* mark = static_cast<dk::WAYPOINT*>(dk::SaveBlock_ResolveReference(waypoint_id, 0x26));
    const auto* restored_trail = static_cast<dk::TRAIL*>(dk::SaveBlock_ResolveReference(trail_id, 0x1F));
    const auto* restored_selected = static_cast<dk::UNIT_LIST_NODE*>(dk::SaveBlock_ResolveReference(selected_id, 0x23));
    const auto* display = static_cast<dk::DISPLAY_ELEMENT*>(dk::SaveBlock_ResolveReference(element_id, 0x0B));
    const auto* list = static_cast<dk::GLL*>(dk::SaveBlock_ResolveReference(list_id, 0x69));
    const auto* regions = static_cast<dk::GLL*>(dk::SaveBlock_ResolveReference(regions_id, 0x92));
    const auto* cached_list = static_cast<dk::C_LINKED_LIST*>(dk::SaveBlock_ResolveReference(cached_id, 0x6F));
    const auto* saved_state = static_cast<dk::END_STATE*>(dk::SaveBlock_ResolveReference(state_id, 0x43));
    CHECK(restored && !restored->previous && restored->next && restored->next->previous == restored);
    CHECK(!restored->next->next && restored->next->steps[31] == 7);
    CHECK(mark && mark->action == 2 && mark->x == 15 && mark->y == 20 && mark->delay == 12);
    CHECK(restored_trail && restored_trail->head == mark && restored_trail->tail == mark);
    CHECK(restored_selected && !restored_selected->next && restored_selected->handle.pointer == &reloaded_unit);
    CHECK(display && display->x == 24 && display->flags == 17 && display->connected_next == display);
    CHECK(restored_buckets[7] == display && !restored_buckets[6] && !restored_buckets[8]);
    CHECK(!display->sprite && !display->connected_previous);
    CHECK(list && list->head && list->head == list->current && list->head == list->tail);
    CHECK(list->count == 1 && list->position == 1 && reinterpret_cast<std::intptr_t>(list->head->data) == -3);
    CHECK(regions && regions->head && regions->head->data == &reloaded_region);
    CHECK(cached_list && cached_list->count == 2 && cached_list->modified == 1);
    CHECK(cached_list->head && cached_list->head->data == &reloaded_unit);
    CHECK(cached_list->tail && cached_list->tail == cached_list->cached_cell);
    CHECK(cached_list->head->next == cached_list->tail && cached_list->tail->previous == cached_list->head);
    const auto* saved_force = static_cast<const dk::SPECIAL_FORCES*>(dk::SaveBlock_ResolveReference(force_id, 0x84));
    CHECK(saved_force && saved_force->team == 2 && saved_force->arguments[2] == 48);
    CHECK(saved_force->units.count == 1 && saved_force->units.head == saved_force->units.cached_cell);
    CHECK(saved_force->units.head && reinterpret_cast<std::intptr_t>(saved_force->units.head->data) == 41);
    const auto* saved_strategy = static_cast<const dk::STRATEGY_MAP*>(dk::SaveBlock_ResolveReference(strategy_id, 0x8B));
    CHECK(saved_strategy && saved_strategy->field_0x24 == 4 && saved_strategy->field_0x28 == 5);
    CHECK(!saved_strategy->teams[0] && !saved_strategy->teams[8]);
    CHECK(saved_state && saved_state->action_lists[4] == list && saved_state->stop_messages == 1);
    const auto action = [saved_state](std::size_t slot) {
        const auto* actions = saved_state->action_lists[slot];
        CHECK(actions && actions->head);
        return actions->head->data;
    };
    const auto* saved_priority = static_cast<const dk::EndRegionPriority*>(action(0));
    CHECK(saved_priority && saved_priority->region == &reloaded_region && saved_priority->third == 48);
    const auto* saved_flag = static_cast<const dk::EndActionPair*>(action(1));
    CHECK(saved_flag && saved_flag->first == 3 && saved_flag->second == 1);
    const auto* saved_requirement = static_cast<const dk::EndForceRequirement*>(action(2));
    CHECK(saved_requirement && saved_requirement->count == 2 && !saved_requirement->type);
    CHECK(std::strcmp(saved_requirement->symbol, "Scout") == 0);
    CHECK(action(7) && std::strcmp(static_cast<const char*>(action(7)), "Ready") == 0);
    CHECK(restored_tree && restored_tree->states && restored_tree->states->head->data == saved_state);
    CHECK(restored_tree->current == 1 && restored_tree->elapsed == 20 && restored_tree->time_limit == 200);
    CHECK(std::strcmp(static_cast<const char*>(restored_tree->allocated_data), "Mission") == 0);
    CHECK(std::strcmp(saved_state->aip_name, "test.aip") == 0 && !saved_state->aip);
    CHECK(saved_state->allocated_data && static_cast<const std::int32_t*>(saved_state->allocated_data)[0] == -1);
    CHECK(saved_state->conditions && saved_state->conditions->head);
    const auto* saved_condition = static_cast<const dk::END_CONDITION*>(saved_state->conditions->head->data);
    CHECK(saved_condition && saved_condition->arguments[2] == 50);
    CHECK(std::strcmp(saved_condition->description, "Condition") == 0);
    CHECK(saved_condition->criteria && saved_condition->criteria->kind == 2);
    const auto* saved_conjunction = saved_condition->criteria->child;
    CHECK(saved_conjunction && saved_conjunction->kind == 1 && saved_conjunction->list);
    CHECK(saved_conjunction->list->head);
    const auto* saved_item = static_cast<const dk::END_CRITERIA*>(saved_conjunction->list->head->data);
    CHECK(saved_item && saved_item->kind == 5 && saved_item->region == &reloaded_region);
    CHECK(saved_item->arguments[4] == 2 && std::strcmp(saved_item->name, "power") == 0);
    dk::SaveBlock_Discard();
    dk::SaveBlock_Shutdown();
    dk::SavePtr_Shutdown();
    CHECK(dk::Cfile_Close(file));

    {
        std::fstream invalid(path, std::ios::in | std::ios::out | std::ios::binary);
        constexpr auto first_id = 3 * sizeof(std::uint32_t); // Count, marker, descriptor.
        invalid.seekp(first_id);
        invalid.put('\0');
        CHECK(invalid.good());
    }
    CHECK(dk::Cfile_Open(file, path.c_str()));
    dk::SavePtr_Init();
    dk::SaveBlock_Init();
    dk::save_mode() |= skip_pointer_capture;
    dk::Save_Block_(3, &reloaded_unit, 0x20, sizeof(reloaded_unit));
    dk::Save_Block_(3, &reloaded_region, 0x5A, sizeof(reloaded_region));
    auto* preserved_root = &tree;
    // Register the expected root slot without walking a different live tree.
    dk::Save_Block_(1, &preserved_root, 0x6D, sizeof(preserved_root));
    dk::Save_Block_(1, restored_buckets, dk::display_bucket_save_tag, sizeof(restored_buckets));
    dk::save_mode() = previous_mode;
    CHECK(!dk::Save_ReadBlockList(file) && preserved_root == &tree);
    dk::SaveBlock_Shutdown();
    dk::SavePtr_Shutdown();
    CHECK(dk::Cfile_Close(file));
    dk::Cfile_Destruct(file);
    CHECK(std::remove(path.c_str()) == 0);
}

void overlay_explosion_round_trip() {
    dk::EXPLOSION_TYPE type{};
    dk::EXPLOSION_ANIMATION animation{};
    dk::EXPLOSION explosion{};
    dk::OVERLAY overlay{};
    dk::DISPLAY_ELEMENT element{};
    auto* overlay_root = &overlay;
    auto* explosion_root = &explosion;
    std::int32_t serial = 66;
    std::uint32_t counts[]{1, 0x81020304U, 0xFFFFFFFFU};
    std::uint32_t local_words[]{0x12345678U, 0U};
    std::uint32_t* row[]{local_words, nullptr, counts};
    std::uint32_t** matrix[]{row};
    dk::BUILDING building{};
    building.id = 40;
    dk::BUILDING_TYPE building_type{};
    dk::BUILDING saved_as_building{};
    saved_as_building.type = &building_type;
    saved_as_building.id = 55;
    saved_as_building.team = 2;
    saved_as_building.hp = 150;
    saved_as_building.tile_x = 6;
    saved_as_building.rally = {20, 21};
    saved_as_building.exit = {22, 23};
    saved_as_building.cluster = {-1, -1};
    saved_as_building.upgrade_overlay = &overlay;
    saved_as_building.next = &building;
    saved_as_building.production_influence[15].next = &saved_as_building;
    dk::BUILD_ID maker{&building, building.id};
    dk::GLL_NODE maker_node{nullptr, nullptr, &maker};
    dk::GLL makers{&maker_node, &maker_node, &maker_node, 1, 1};
    dk::ProductionQueue production{{&building, building.id}, &makers, 7, 0, 1, nullptr};
    dk::MINI_BUILDING mini{};
    mini.building = maker;
    mini.x = 7;
    mini.width = 3;
    mini.fogged = 1;
    auto* mini_root = &mini;
    dk::UNIT queued_unit{};
    queued_unit.id = 129;
    saved_as_building.occupants[2] = {&queued_unit, queued_unit.id};
    dk::BuildingQueueEntry overflow_entry{{&queued_unit, queued_unit.id}, 23};
    dk::C_LIST_CELL overflow_cell{&overflow_entry, nullptr, nullptr};
    dk::BuildingUnitQueue building_queue{};
    dk::BuildingPackage building_package{5, &queued_unit};
    dk::PART_TYPE part_type{};
    dk::PART part{};
    part.id = 54;
    part.type = &part_type;
    part.owner = &queued_unit;
    part.element = &element;
    part.active.mode = 2;
    part.active.target = {};
    part.active.target.kind = 3;
    part.active.target.building = {&saved_as_building, saved_as_building.id};
    part.active.target.tile_x = 18;
    part.active.tick = -1;
    part.pending.mode = 3;
    part.pending.target_angle = 0x123400U;
    part.ammo[2] = {23, 24};
    building_queue.overflow = {0, &overflow_cell, 1, &overflow_cell, &overflow_cell};
    building_queue.occupied = 5;
    building_queue.front[0] = {{&queued_unit, queued_unit.id}, 5};
    char ai_name[] = "default";
    char empty_name[] = "";
    dk::AiFsmChoice choice{{ai_name, nullptr, empty_name}, 2};
    dk::UNIT_LIST_NODE selected_node{{&queued_unit, queued_unit.id}, nullptr};
    dk::WAYPOINT rally{3, 10, 12, 0, nullptr, nullptr};
    dk::TEAM team{};
    dk::AITargetCell grid_payload{};
    grid_payload.x = 12;
    grid_payload.threat = -15;
    dk::SORTLIST_ENTRY sort_entry{&grid_payload, -0.0};
    void* sort_entries[]{&sort_entry, nullptr};
    dk::SORTLIST sort_list{sort_entries, 1, 2};
    dk::AI_SQUAD squad{};
    squad.id = 23;
    squad.x = -1;
    squad.strength = 50;
    squad.goal = reinterpret_cast<dk::SCHEDULE_GOAL*>(&grid_payload);
    grid_payload.squad = &squad;
    dk::C_LIST_CELL squad_node{&squad, nullptr, nullptr};
    dk::SCHEDULE_MATCH match{};
    match.source = &squad;
    match.destination = &squad;
    match.retained = 1;
    match.source_strength = 50;
    match.score = 1.25F;
    match.goal = squad.goal;
    dk::SORTLIST_ENTRY match_entry{&match, 0.5};
    void* match_entries[]{&match_entry};
    dk::SORTLIST match_list{match_entries, 1, 1};
    dk::STRATEGY_MAP save_map{};
    save_map.field_0x24 = 1;
    save_map.field_0x28 = 2;
    void* squad_row[]{&squad, nullptr};
    void** squad_grid[]{squad_row};
    void*** squad_grid_root = squad_grid;
    dk::AI_PRIORITY_NODE priority_nodes[]{{15, 0, 9, 3}, {21, 0, 17, -2}};
    dk::AI_PRIORITY_LEVEL priority_levels[]{{6, 2, 2, priority_nodes}};
    dk::AI_CONSTRUCTION_ACCOUNT account{1, priority_levels};
    dk::AI_CONSTRUCTION_PROGRAM program{};
    program.accounts[31] = &account;
    auto* program_root = &program;
    dk::AI_TEAM ai_team{};
    ai_team.index = 2;
    ai_team.rows = 1;
    ai_team.columns = 2;
    ai_team.grid = squad_grid;
    ai_team.top_match = -77;
    ai_team.lowest_match = -3.25;
    ai_team.maximum_priority = 1.125;
    ai_team.resources_collected = 1;
    ai_team.match_index = 8;
    ai_team.construction_program = &program;
    ai_team.balances[31] = 100;
    ai_team.build_queue.count = 1;
    ai_team.build_queue.nodes[0] = {2, 21, 31, 2, priority_nodes, 1};
    dk::UNIT_TYPE opposing_type{};
    dk::UNIT active_unit{};
    active_unit.id = 130;
    active_unit.type = &opposing_type;
    active_unit.team = 2;
    active_unit.category = 3;
    active_unit.hp = 42;
    active_unit.current_order.kind = 1;
    active_unit.current_order.time = 88;
    active_unit.current_order.data.attack.target.kind = 3;
    active_unit.current_order.data.attack.target.building = {&saved_as_building, saved_as_building.id};
    active_unit.current_order.data.attack.origin_x = 19;
    active_unit.next_order.kind = 10;
    active_unit.next_order.data.unit = {{&queued_unit, queued_unit.id}, 4};
    active_unit.deferred_order.kind = 6;
    active_unit.deferred_order.target.kind = 2;
    active_unit.deferred_order.target.unit = {&active_unit, active_unit.id};
    active_unit.influence_links[15].previous = &active_unit;
    saved_as_building.builder = &active_unit;
    dk::AIP profile{};
    profile.construction_program = &program;
    profile.construction_budget[31] = 900;
    profile.minimum_matching_ratio = 0.125;
    profile.assignments[199] = &opposing_type;
    profile.enemy_weight[199] = 1.75F;
    ai_team.profile = &profile;
    squad.owner = &ai_team;
    std::memcpy(profile.debug_name, "fixture.aip", sizeof("fixture.aip"));
    dk::AiReservedAreas reserved_areas{};
    reserved_areas.entries[31] = {-4, 17, 7, 9};
    dk::AiReservationFlags reserved_flags{};
    reserved_flags.entries[31] = 0x80;
    dk::AiResourceProducer producer{};
    producer.building_id = 55;
    producer.teams[8] = {4, 1, -22};
    team.type = 2;
    team.unit_head = &queued_unit;
    team.unit_heads_by_category[3] = &queued_unit;
    team.building_head = &building;
    team.unit_list = {1, &selected_node, &selected_node};
    team.unit_count = 1;
    team.trails[29] = {&rally, &rally};
    team.seen_resources[3] = 9000;
    team.relations[1] = 4;
    animation.display = &element;
    animation.iterator.frame = 5;
    animation.hotspot = 7;
    explosion.id = 65;
    explosion.type = &type;
    explosion.animations = &animation;
    explosion.position = {45, 70};
    overlay.type = -1;
    overlay.static_mode = 3;
    overlay.static_section = 4;
    overlay.animation.frame = 10;
    overlay.explosion = {&explosion, explosion.id};
    overlay.element = &element;

    const auto path = save_path("effects");
    auto* file = dk::Cfile_Construct();
    CHECK(file && dk::Cfile_Create(file, path.c_str(), 0));
    const auto register_roots = [&] {
        dk::Save_Block_(3, &type, 0x0E, sizeof(type));
        dk::Save_Block_(3, &building, 0x08, sizeof(building));
        dk::Save_Block_(3, &building_type, 0x0A, sizeof(building_type));
        dk::Save_Block_(3, &queued_unit, 0x20, sizeof(queued_unit));
        dk::Save_Block_(3, &part_type, 0x17, sizeof(part_type));
        dk::Save_Block_(3, &opposing_type, 0x24, sizeof(opposing_type));
        dk::Save_Block_(1, &overlay_root, dk::overlay_root_save_tag, sizeof(overlay_root));
        dk::Save_Block_(1, &explosion_root, dk::explosion_root_save_tag, sizeof(explosion_root));
        dk::Save_Block_(1, &serial, dk::scalar_save_tag, sizeof(serial));
        dk::Save_Block_(1, &production, 0x36, sizeof(production));
        dk::Save_Block_(1, counts, 0x03, sizeof(counts));
        dk::Save_RegisterPointerArray(1, matrix, 1, 1, 0x01);
        dk::Save_RegisterPointerArray(1, &mini_root, 1, 1, 0x11);
        dk::Save_Block_(1, &choice, 0x85, sizeof(choice));
        dk::Save_Block_(1, &team, 0x28, sizeof(team));
        dk::Save_RegisterPointerArray(1, &program_root, 1, 1, 0x01);
        dk::Save_RegisterPointerArray(1, &squad_grid_root, 1, 1, 0x01);
        dk::Save_Block_(1, &reserved_areas, dk::ai_reserved_areas_save_tag, sizeof(reserved_areas));
        dk::Save_Block_(1, &reserved_flags, dk::ai_reservation_flags_save_tag, sizeof(reserved_flags));
    };
    dk::SavePtr_Init();
    dk::SaveBlock_Init();
    register_roots();
    dk::Save_Block_(0, &overlay, 0x12, sizeof(overlay));
    dk::Save_Block_(0, &explosion, 0x0C, sizeof(explosion));
    dk::Save_Block_(0, &animation, 0x32, sizeof(animation));
    dk::Save_Block_(0, &element, 0x0B, sizeof(element));
    dk::Save_GetAcceleratedProductionBuildingList(&makers);
    dk::Save_Block_(0, local_words, 0x03, sizeof(local_words));
    dk::Save_RegisterPointerArray(0, row, 3, 2, 0x03);
    dk::Save_Block_(0, &mini, 0x11, sizeof(mini));
    dk::Save_GetUnitsQueuedAtBuilding(&building_queue);
    dk::Save_Block_(0, &building_package, 0x09, sizeof(building_package));
    dk::Save_GetPartNodes(&part);
    dk::Save_GetBuildingNodes(&saved_as_building);
    dk::Save_GetUnitNodes(&active_unit);
    for (auto* name : choice.names) dk::Save_RegisterString(name);
    dk::Save_GetUnitListNodes(&selected_node);
    dk::Save_GetWaypointNodes(&rally);
    dk::AI_SaveSortlistTeamMapgrid(&sort_list);
    dk::Save_Block_(0, &grid_payload, 0x76, sizeof(grid_payload));
    dk::Save_Block_(0, &profile, 0x56, sizeof(profile));
    dk::Save_Block_(0, &profile, 0x56, sizeof(profile));
    dk::Save_Block_(0, &producer, 0x8E, sizeof(producer));
    dk::AI_SaveSquadList(&squad_node, 1);
    auto* previous_strategy_map = dk::strategy_map();
    dk::strategy_map() = &save_map;
    dk::AI_SaveGridcellSquads(squad_grid);
    dk::AI_SaveStrategyMapTeam(&ai_team);
    dk::strategy_map() = previous_strategy_map;
    dk::AI_SaveSortlistSquadMatching(&match_list);
    dk::AI_SaveConstructionProgram(&program);
    dk::SaveBlock_AssignIds();
    const auto profile_id = dk::SaveBlock_ReferenceID(&profile, 0x56);
    const auto producer_id = dk::SaveBlock_ReferenceID(&producer, 0x8E);
    CHECK(profile_id && producer_id == profile_id + 1);
    const auto words_id = dk::SaveBlock_ReferenceID(local_words, 0x03);
    const auto queue_id = dk::SaveBlock_ReferenceID(&building_queue, 0x35);
    const auto package_id = dk::SaveBlock_ReferenceID(&building_package, 0x09);
    const auto part_id = dk::SaveBlock_ReferenceID(&part, 0x14);
    const auto building_id = dk::SaveBlock_ReferenceID(&saved_as_building, 0x08);
    const auto active_unit_id = dk::SaveBlock_ReferenceID(&active_unit, 0x20);
    const auto sort_list_id = dk::SaveBlock_ReferenceID(&sort_list, 0x72);
    const auto squad_id = dk::SaveBlock_ReferenceID(&squad, 0x29);
    const auto match_id = dk::SaveBlock_ReferenceID(&match, 0x86);
    const auto ai_team_id = dk::SaveBlock_ReferenceID(&ai_team, 0x89);
    CHECK(dk::Save_WriteBlockList(file));
    dk::SaveBlock_Shutdown();
    dk::SavePtr_Shutdown();
    CHECK(dk::Cfile_Close(file));

    overlay_root = nullptr;
    explosion_root = nullptr;
    serial = 0;
    production = {};
    std::ranges::fill(counts, 0);
    matrix[0] = nullptr;
    mini_root = nullptr;
    choice = {};
    team = {};
    program_root = nullptr;
    squad_grid_root = nullptr;
    reserved_areas = {};
    reserved_flags = {};
    CHECK(dk::Cfile_Open(file, path.c_str()));
    dk::SavePtr_Init();
    dk::SaveBlock_Init();
    const auto previous_mode = dk::save_mode();
    dk::save_mode() |= 4U;
    register_roots();
    dk::save_mode() = previous_mode;
    CHECK(dk::Save_ReadBlockList(file));
    CHECK(overlay_root && explosion_root && serial == 66);
    CHECK(counts[0] == 1 && counts[1] == 0x81020304U && counts[2] == 0xFFFFFFFFU);
    const auto* words = static_cast<const std::uint32_t*>(dk::SaveBlock_ResolveReference(words_id, 0x03));
    CHECK(words && words[0] == 0x12345678U && words[1] == 0);
    CHECK(matrix[0] && matrix[0] != row && matrix[0][0] == words);
    CHECK(matrix[0][1] == nullptr && matrix[0][2] == nullptr);
    CHECK(row[2] == counts); // Unused native slots were not touched.
    CHECK(mini_root && mini_root != &mini && mini_root->building.pointer == &building);
    CHECK(mini_root->x == 7 && mini_root->width == 3 && mini_root->fogged == 1);
    CHECK(!mini_root->next && !mini_root->grid_next);
    const auto* restored_queue = static_cast<const dk::BuildingUnitQueue*>(dk::SaveBlock_ResolveReference(queue_id, 0x35));
    CHECK(restored_queue && restored_queue->occupied == 5 && restored_queue->overflow.count == 1);
    CHECK(restored_queue->front[0].id.pointer == &queued_unit && restored_queue->front[0].previous_order == 5);
    CHECK(!restored_queue->front[1].id.pointer && restored_queue->front[1].id.id == -1);
    const auto* pending = restored_queue->overflow.head;
    CHECK(pending && pending == restored_queue->overflow.tail && pending == restored_queue->overflow.cached_cell);
    const auto* queued = static_cast<const dk::BuildingQueueEntry*>(pending->data);
    CHECK(queued && queued->id.pointer == &queued_unit && queued->previous_order == 23);
    const auto* package = static_cast<const dk::BuildingPackage*>(dk::SaveBlock_ResolveReference(package_id, 0x09));
    CHECK(package && package->equivalent_type == 5 && package->retained_unit == &queued_unit);
    const auto* restored_part = static_cast<const dk::PART*>(dk::SaveBlock_ResolveReference(part_id, 0x14));
    CHECK(restored_part && restored_part->owner == &queued_unit && restored_part->type == &part_type);
    CHECK(restored_part->element == overlay_root->element && restored_part->id == 54);
    CHECK(restored_part->active.mode == 2 && restored_part->active.tick == -1);
    CHECK(restored_part->active.target.kind == 3 && restored_part->active.target.tile_x == 18);
    CHECK(restored_part->pending.mode == 3 && restored_part->pending.target_angle == 0x123400U);
    CHECK(restored_part->ammo[2].remaining == 23 && restored_part->ammo[2].field_04 == 24);
    const auto* restored_building = static_cast<const dk::BUILDING*>(dk::SaveBlock_ResolveReference(building_id, 0x08));
    CHECK(restored_building && restored_building != &saved_as_building && restored_building->id == 55);
    CHECK(restored_part->active.target.building.pointer == restored_building);
    CHECK(restored_building->hp == 150 && restored_building->team == 2 && restored_building->tile_x == 6);
    CHECK(restored_building->rally.x == 20 && restored_building->rally.y == 21 &&
          restored_building->exit.x == 22 && restored_building->exit.y == 23 &&
          restored_building->cluster.x == -1 && restored_building->cluster.y == -1);
    CHECK(restored_building->type == &building_type && restored_building->upgrade_overlay == overlay_root);
    CHECK(restored_building->occupants[2].pointer == &queued_unit && !restored_building->occupants[0].pointer);
    CHECK(restored_building->next == &building && restored_building->production_influence[15].next == restored_building);
    const auto* restored_unit = static_cast<const dk::UNIT*>(dk::SaveBlock_ResolveReference(active_unit_id, 0x20));
    CHECK(restored_unit && restored_unit != &active_unit && restored_unit->hp == 42);
    CHECK(restored_unit->type == &opposing_type && restored_building->builder == restored_unit);
    CHECK(restored_unit->current_order.kind == 1 && restored_unit->current_order.time == 88);
    CHECK(restored_unit->current_order.data.attack.origin_x == 19);
    CHECK(restored_unit->current_order.data.attack.target.building.pointer == restored_building);
    CHECK(restored_unit->next_order.kind == 10 && restored_unit->next_order.data.unit.handle.pointer == &queued_unit);
    CHECK(restored_unit->next_order.data.unit.attempts == 4);
    CHECK(restored_unit->deferred_order.kind == 6 && restored_unit->deferred_order.target.unit.pointer == restored_unit);
    CHECK(restored_unit->influence_links[15].previous == restored_unit && !restored_unit->pending_building.pointer);
    CHECK(choice.variation == 2 && choice.names[0] && choice.names[0] != ai_name);
    CHECK(std::strcmp(choice.names[0], "default") == 0 && !choice.names[1]);
    CHECK(choice.names[2] && *choice.names[2] == '\0');
    CHECK(team.type == 2 && team.seen_resources[3] == 9000 && team.relations[1] == 4);
    CHECK(team.building_head == &building && team.unit_head == &queued_unit);
    CHECK(team.unit_heads_by_category[3] == &queued_unit && !team.unit_heads_by_category[2]);
    CHECK(team.unit_count == 1 && team.unit_list.count == 1 && team.unit_list.head == team.unit_list.tail);
    CHECK(team.unit_list.head && team.unit_list.head->handle.pointer == &queued_unit);
    CHECK(team.trails[29].head && team.trails[29].head == team.trails[29].tail && team.trails[29].head->x == 10);
    const auto* restored_sort = static_cast<const dk::SORTLIST*>(dk::SaveBlock_ResolveReference(sort_list_id, 0x72));
    CHECK(restored_sort && restored_sort->count == 1 && restored_sort->capacity == 2);
    CHECK(restored_sort->entries && !restored_sort->entries[1]);
    const auto* restored_entry = static_cast<const dk::SORTLIST_ENTRY*>(restored_sort->entries[0]);
    CHECK(restored_entry && restored_entry->data && restored_entry->data != &grid_payload);
    const auto* restored_cell = static_cast<const dk::AITargetCell*>(restored_entry->data);
    CHECK(restored_cell->x == 12 && restored_cell->threat == -15);
    CHECK(std::bit_cast<std::uint64_t>(restored_entry->key) == std::bit_cast<std::uint64_t>(-0.0));
    const auto* restored_squad = static_cast<const dk::AI_SQUAD*>(dk::SaveBlock_ResolveReference(squad_id, 0x29));
    const auto* restored_match = static_cast<const dk::SCHEDULE_MATCH*>(dk::SaveBlock_ResolveReference(match_id, 0x86));
    CHECK(restored_squad && restored_squad != &squad && restored_squad->id == 23);
    CHECK(restored_squad->x == -1 && restored_squad->strength == 50);
    CHECK(restored_match && restored_match->source == restored_squad && restored_match->destination == restored_squad);
    CHECK(restored_match->source_strength == 50 && restored_match->score == 1.25F && restored_match->retained == 1);
    CHECK(squad_grid_root && squad_grid_root != squad_grid && squad_grid_root[0]);
    CHECK(squad_grid_root[0][0] == restored_squad && !squad_grid_root[0][1]);
    CHECK(restored_cell->squad == restored_squad && restored_match->goal == restored_squad->goal);
    CHECK(static_cast<const void*>(restored_match->goal) == restored_cell);
    CHECK(program_root && program_root != &program && !program_root->accounts[0]);
    const auto* restored_account = static_cast<const dk::AI_CONSTRUCTION_ACCOUNT*>(program_root->accounts[31]);
    CHECK(restored_account && restored_account->count == 1 && restored_account->levels);
    const auto& restored_level = restored_account->levels[0];
    CHECK(restored_level.kind == 2 && restored_level.first == 6 && restored_level.count == 2);
    CHECK(restored_level.nodes && restored_level.nodes[0].id == 15 && restored_level.nodes[0].count == 9);
    CHECK(restored_level.nodes[1].id == 21 && restored_level.nodes[1].third == -2);
    const auto* restored_profile = static_cast<const dk::AIP*>(dk::SaveBlock_ResolveReference(profile_id, 0x56));
    CHECK(restored_profile && restored_profile != &profile && restored_profile->construction_program == program_root);
    CHECK(restored_profile->construction_budget[31] == 900 && restored_profile->minimum_matching_ratio == 0.125);
    CHECK(restored_profile->assignments[199] == &opposing_type && !restored_profile->assignments[0]);
    CHECK(restored_profile->enemy_weight[199] == 1.75F && std::strcmp(restored_profile->debug_name, "fixture.aip") == 0);
    const auto* restored_ai_team = static_cast<const dk::AI_TEAM*>(dk::SaveBlock_ResolveReference(ai_team_id, 0x89));
    CHECK(restored_ai_team && restored_ai_team != &ai_team && restored_ai_team->index == 2);
    CHECK(restored_ai_team->profile == restored_profile && restored_squad->owner == restored_ai_team);
    CHECK(restored_ai_team->grid == squad_grid_root && restored_ai_team->maximum_priority == 1.125);
    CHECK(restored_ai_team->top_match == -77 && restored_ai_team->lowest_match == -3.25);
    CHECK(restored_ai_team->resources_collected == 1 && restored_ai_team->match_index == 8);
    CHECK(restored_ai_team->balances[31] == 100 && restored_ai_team->construction_program == program_root);
    CHECK(restored_ai_team->build_queue.nodes[0].priority_nodes == restored_level.nodes);
    CHECK(restored_ai_team->build_queue.nodes[0].priority_index == 1);
    const auto& restored_area = reserved_areas.entries[31];
    CHECK(restored_area.x == -4 && restored_area.y == 17 && restored_area.width == 7 && restored_area.height == 9);
    CHECK(reserved_flags.entries[31] == 0x80 && reserved_flags.entries[0] == 0);
    const auto* restored_producer = static_cast<const dk::AiResourceProducer*>(
        dk::SaveBlock_ResolveReference(producer_id, 0x8E));
    CHECK(restored_producer && restored_producer != &producer && restored_producer->building_id == 55);
    CHECK(restored_producer->teams[8].assigned == 4 && restored_producer->teams[8].controlled == 1 &&
          restored_producer->teams[8].score == -22);
    CHECK(production.primary.pointer == &building && production.primary.id == 40);
    CHECK(production.priority == 7 && production.primary_paused == 1 && !production.paused);
    CHECK(production.makers && production.makers->head);
    const auto* restored_maker = static_cast<const dk::BUILD_ID*>(production.makers->head->data);
    CHECK(restored_maker && restored_maker->pointer == &building && restored_maker->id == 40);
    CHECK(overlay_root->type == -1 && overlay_root->static_mode == 3 && overlay_root->static_section == 4);
    CHECK(overlay_root->animation.frame == 10 && !overlay_root->animation.type);
    CHECK(overlay_root->explosion.pointer == explosion_root && dk::Expl_ValidExpl(&overlay_root->explosion));
    CHECK(explosion_root->type == &type && explosion_root->position.x == 45 && explosion_root->position.y == 70);
    CHECK(explosion_root->animations && explosion_root->animations->display == overlay_root->element);
    CHECK(explosion_root->animations->iterator.frame == 5 && explosion_root->animations->hotspot == 7);
    CHECK(!overlay_root->grid_next && !overlay_root->grid_previous);
    dk::SaveBlock_Discard();
    dk::SaveBlock_Shutdown();
    dk::SavePtr_Shutdown();
    CHECK(dk::Cfile_Close(file));
    dk::Cfile_Destruct(file);
    CHECK(std::remove(path.c_str()) == 0);
}

void fog_grids_round_trip() {
    const auto previous_width = dk::g_map_width;
    const auto previous_height = dk::g_map_height;
    const auto previous_low = std::to_array(dk::low_fog_grids);
    const auto previous_high = std::to_array(dk::high_fog_grids);
    dk::g_map_width = 2;
    dk::g_map_height = 2;
    std::uint16_t cells[18][2][2]{};
    std::uint16_t* rows[18][2]{};
    for (unsigned grid = 0; grid < 18; ++grid) {
        rows[grid][0] = cells[grid][0];
        rows[grid][1] = cells[grid][1];
        (grid < 9 ? dk::low_fog_grids[grid] : dk::high_fog_grids[grid - 9]) = rows[grid];
        cells[grid][0][1] = static_cast<std::uint16_t>(0x8000U + grid);
        cells[grid][1][0] = static_cast<std::uint16_t>(grid + 1);
    }

    dk::SaveWriter writer(0);
    CHECK(dk::Fog_WriteArchive(writer));
    CHECK(writer.bytes().size() == 12 + 4 * dk::fog_archive_cell_bytes);
    CHECK(writer.bytes()[14] == std::byte{0} && writer.bytes()[15] == std::byte{0x80});

    for (auto& grid : cells)
        for (auto& row : grid) std::ranges::fill(row, 0xFFFFU);
    dk::FogArchive archive;
    dk::SaveReader truncated(writer.bytes().first(writer.bytes().size() - 1));
    CHECK(!dk::Fog_ReadArchive(truncated, archive) && cells[0][0][1] == 0xFFFFU);
    dk::SaveReader reader(writer.bytes());
    CHECK(dk::Fog_ReadArchive(reader, archive) && reader.at_end());
    dk::Fog_ApplyArchive(archive);
    for (unsigned grid = 0; grid < 18; ++grid) {
        CHECK(cells[grid][0][0] == 0 && cells[grid][0][1] == 0x8000U + grid);
        CHECK(cells[grid][1][0] == grid + 1 && cells[grid][1][1] == 0);
    }

    dk::g_map_width = previous_width;
    dk::g_map_height = previous_height;
    std::ranges::copy(previous_low, dk::low_fog_grids);
    std::ranges::copy(previous_high, dk::high_fog_grids);
}

void truncated_gameplay_keeps_live_state() {
    const auto path = save_path("truncated");
    auto* file = dk::Cfile_Construct();
    CHECK(file && dk::Cfile_Create(file, path.c_str(), 0));
    dk::g_single_player = 1;
    CHECK(dk::Save_WriteTacticsState(file));
    CHECK(dk::Cfile_Close(file));

    dk::g_single_player = 0;
    CHECK(dk::Cfile_Open(file, path.c_str()));
    CHECK(!dk::Save_ReadMain(file) && dk::g_single_player == 0);
    CHECK(dk::Cfile_Close(file));
    dk::Cfile_Destruct(file);
    CHECK(std::remove(path.c_str()) == 0);
}

void discard_shared_allocation_once() {
    constexpr unsigned skip_pointer_capture = 4;
    const auto previous_mode = dk::save_mode();
    auto* allocation = dk::dk_malloc(sizeof(int));
    CHECK(allocation);
    dk::SaveBlock_Init();
    dk::save_mode() |= skip_pointer_capture;
    dk::Save_Block_(0, allocation, 3, sizeof(int));
    dk::Save_Block_(0, allocation, 3, sizeof(int));
    CHECK(dk::SaveBlock_Count() == 2);
    dk::save_mode() = previous_mode;
    dk::SaveBlock_Discard();
    CHECK(!dk::SaveBlock_First());
    dk::SaveBlock_Shutdown();
}

void construct_queue_round_trip() {
    using namespace dk;

    // A one-cell live map with one unit type and one production building.
    MAPCELL map_cell{};
    MAPCELL* map_data[]{&map_cell};
    PATH_CELL path_cell{};
    PATH_CELL* path_data[]{&path_cell};
    std::uint32_t frontier_entries[2]{};
    PATH_FRONTIER frontier{0, 1, frontier_entries};
    std::uint8_t pixel{}, row_mark{};
    g_map_width = g_map_height = 1;
    map_rows() = map_data;
    path_cell_rows() = path_data;
    path_frontier() = &frontier;
    path_search_state.row_marks = &row_mark;
    igi_minimap.pixels = &pixel;
    Mapgrid_Init();
    Fog_Init(0, "", 0, 0);
    Region_Init();
    Sortdisp_Init();
    Orders_Init();
    Units_InitConstructQueues();

    auto& unit_type = unit_types()[0];
    unit_type = {};
    unit_type.prerequisite_id = unit_type.equivalence_id = 1;
    unit_type_count() = 1;
    BUILDING_TYPE building_type{};
    building_type.prerequisite_id = building_type.equivalence_id = 2;
    native_building_types() = &building_type;
    native_building_type_count() = 1;
    PREREQ_Init();

    auto* factory = static_cast<BUILDING*>(dk_calloc(1, sizeof(BUILDING)));
    CHECK(factory);
    constexpr int factory_id = 42;
    factory->id = factory_id;
    factory->type = &building_type;
    teams()[0].building_head = factory;
    teams()[0].relations[0] = 1;
    Mapgrid_PutBuilding(factory, 0, 0);

    std::strcpy(scenario_paths.name, "queue-test");
    g_original_authorized = 1;
    igi_build_panel.mode = -1; // No HUD widgets in this fixture.
    shell_progress = {};
    shell_progress.scenario_mode = 0xEB;
    const auto path = save_path("construct-queue");
    const auto check_queue = [&](bool populated) {
        int type{}, building{};
        if (populated) {
            CHECK(Units_ReadConstructQueueEntry(0, type, building) && type == 0 && building == -1);
            CHECK(Units_ReadConstructQueueEntry(1, type, building) && type == 0 && building == factory_id);
        }
        CHECK(!Units_ReadConstructQueueEntry(populated ? 2 : 0, type, building));
        CHECK(Units_NumberOnConstructQueue(0) == (populated ? 2 : 0));
        CHECK(Units_NumberOnConstructQueueForBuilding(0, -1) == (populated ? 1 : 0));
        CHECK(Units_NumberOnConstructQueueForBuilding(0, factory_id) == (populated ? 1 : 0));
    };

    CHECK(Units_AddToConstructQueue(0, -1) && Units_AddToConstructQueue(0, factory_id));
    CHECK(Save_WriteGame(path.c_str(), 0));
    check_queue(true);

    Units_ClearConstructQueue();
    CHECK(Units_AddToConstructQueue(0, factory_id));
    CHECK(Save_ReadGame(path.c_str(), 1) == 0);
    CHECK(teams()[0].building_head && teams()[0].building_head->id == factory_id);
    check_queue(true);

    const auto size = std::filesystem::file_size(path);
    {
        std::ofstream output(path, std::ios::binary | std::ios::app);
        output.put('\0');
        output.close();
        CHECK(!output.fail());
    }
    CHECK(Save_ReadGame(path.c_str(), 1) == 1); // Bytes after a valid trailer.
    std::filesystem::resize_file(path, size - 1);
    CHECK(Save_ReadGame(path.c_str(), 1) == 1); // Truncated trailer.

    constexpr auto trailer_size = 4 + 12 + 4 + 4 + 2 * 8; // Size, DRSV header, tag, count, entries.
    CHECK(size >= trailer_size);
    std::filesystem::resize_file(path, size - trailer_size);
    CHECK(Units_AddToConstructQueue(0, -1));
    CHECK(Save_ReadGame(path.c_str(), 1) == 0); // Save from before the trailer was added.
    check_queue(false);
    CHECK(std::remove(path.c_str()) == 0);

    Mapgrid_RemoveBuilding(teams()[0].building_head, 0, 0);
    void* allocation = teams()[0].building_head;
    dk_free(&allocation);
    teams()[0].building_head = nullptr;
    PREREQ_Done();
    Orders_Close();
    Sortdisp_FreeLists();
    Region_Shutdown();
    Fog_Done();
    Mapgrid_Done();
}

} // namespace

int main() {
    if (!LoadTestOriginalData(DARKREIGN_TEST_ORIGINAL_EXE)) return 1;
#ifndef _WIN32
    dk::posix::ConfigureRoots(".", ".", ".");
#endif
    round_trip();
    rejects_bad_data();
    embedded_object_round_trip();
    shell_progress_round_trip();
    ai_match_round_trip();
    region_round_trip();
    bytemap_graph_round_trip();
    vortex_round_trip();
    shock_wave_round_trip();
    order_queue_round_trip();
    order_selection_resynchronizes();
    projectile_round_trip();
    linked_records_round_trip();
    overlay_explosion_round_trip();
    fog_grids_round_trip();
    truncated_gameplay_keeps_live_state();
    discard_shared_allocation_once();
    construct_queue_round_trip();
}
