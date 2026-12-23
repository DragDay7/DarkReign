#include "sim/world_sync.h"

#include "ai/aibuild.h"
#include "audio/sound.h"
#include "audio/syncstr.h"
#include "core/dk_data.h"
#include "core/dk_globals.h"
#include "core/geom.h"
#include "core/dk_numeric.h"
#include "core/line.h"
#include "core/random.h"
#include "core/sim_math.h"
#include "core/tactics.h"
#include "core/genllist.h"
#include "io/parse_it.h"
#include "io/packman.h"
#include "net/net.h"
#include "net/net_compat.h"
#include "net/net_round.h"
#include "net/net_slot.h"
#include "net/round_wire.h"
#include "render/swave.h"
#include "render/vortex.h"
#include "sim/damage.h"
#include "sim/orders.h"
#include "sim/prereq.h"
#include "sim/unitlist.h"
#include "sim/weapon.h"
#include "world/path.h"
#include "world/fog.h"
#include "world/mapgrid.h"
#include "world/region.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>
#include <string_view>

namespace dk {
void standalone_startup_stage(const char*) {}
}

bool RecoveryCases(const char* packed);
bool TakeoverCases(const char* packed);
bool LoadingEventsCases(const char* packed);
bool LoadingWorkerCases(const char* packed);

namespace {

using dk::world_sync::Digest;
using dk::world_sync::Writer;

bool Check(const char* label, Digest expected, const auto& encode)
{
    Writer writer;
    encode(writer);
    if (writer.Value() == expected)
        return true;
    std::fprintf(stderr, "%s: expected %016llx, got %016llx\n", label,
                 static_cast<unsigned long long>(expected),
                 static_cast<unsigned long long>(writer.Value()));
    return false;
}

bool Codec()
{
    bool ok = Check("empty", 0xcbf29ce484222325ull, [](Writer& w) { w.Bytes({}); });
    ok &= Check("ASCII a", 0xaf63dc4c8601ec8cull, [](Writer& w) { w.U8(0x61); });
    ok &= Check("negative i32", 0x7053767088d9a6c0ull, [](Writer& w) {
        w.U32(static_cast<std::uint32_t>(std::int32_t{-2}));
    });
    ok &= Check("u16 LE", 0x07ee9e07b4b1c883ull, [](Writer& w) { w.U16(0x1234); });
    ok &= Check("u32 LE", 0xcccfd053e47c3365ull, [](Writer& w) { w.U32(0x12345678); });
    ok &= Check("u64 LE", 0x37eb3f3347761c55ull, [](Writer& w) { w.U64(0x0123456789abcdefull); });
    ok &= Check("bytes", 0x37eb3f3347761c55ull, [](Writer& w) {
        const std::byte bytes[] = {std::byte{0}, std::byte{0xef}, std::byte{0xcd},
            std::byte{0xab}, std::byte{0x89}, std::byte{0x67}, std::byte{0x45},
            std::byte{0x23}, std::byte{0x01}, std::byte{0}};
        w.Bytes(std::span(bytes).subspan(1, 8));
    });
    ok &= Check("f32 +0", 0x4d25767f9dce13f5ull, [](Writer& w) { w.F32(0.0f); });
    ok &= Check("f32 -0", 0x4d24f67f9dcd3a75ull, [](Writer& w) { w.F32(-0.0f); });
    ok &= Check("f64 +0", 0xa8c7f832281a39c5ull, [](Writer& w) { w.F64(0.0); });
    ok &= Check("f64 -0", 0xa8c7783228196045ull, [](Writer& w) { w.F64(-0.0); });
    ok &= Check("f32 LE", 0x4b05c77f9c003738ull, [](Writer& w) { w.F32(1.25f); });
    ok &= Check("f64 LE", 0xaaa3693229ade05cull, [](Writer& w) { w.F64(-1.25); });
    return ok;
}

bool Same(const dk::world_sync::Snapshot& a, const dk::world_sync::Snapshot& b)
{
    return a.domains == b.domains && a.world == b.world;
}

bool World()
{
    using namespace dk;
    using world_sync::Capture;
    using world_sync::Snapshot;
    UNIT_TYPE unit_type{};
    BUILDING_TYPE building_type{};
    auto* weapon = Weapon_NewType();
    weapon->kind = 0;
    UNIT units[2]{}, relocated[2]{};
    PART part{}, relocated_part{};
    BUILDING building{}, relocated_building{};
    PROJECTILE projectiles[2]{}, relocated_projectiles[2]{};
    AI_TEAM ai{}, relocated_ai{};
    STRATEGY_MAP strategy{}, relocated_strategy{};
    PathBlock path{}, relocated_path{};
    units[0].type = units[1].type = &unit_type;
    units[0].id = 0;
    units[1].id = 4;
    units[0].hp = 100;
    units[0].next = &units[1];
    units[0].path = {&path, &path, 1, 7, 9};
    units[0].primary_part = &part;
    part.owner = &units[0];
    building.type = &building_type;
    building.action_remaining_ticks = 40;
    building.builder = &units[1];
    projectiles[0].id = 12;
    projectiles[1].id = 14;
    projectiles[0].type = projectiles[1].type = weapon;
    projectiles[0].next = &projectiles[1];
    projectiles[0].owner = {&units[0], units[0].id};
    projectiles[0].velocity_x = 1.0f;
    projectiles[0].target.kind = 1;
    projectiles[0].target.position = {30, 42};
    ai.balances[0] = 300;
    ai.balances[1] = 700;
    strategy.teams[0] = &ai;
    ShockWaveSaveState wave{{{12, 0.0, 7, 10, 11, 12, 1, 2, 3, 1, {{10, 11, 0, 1}}}}};
    VortexSaveState vortex{1, {{14, 10, 11, 12, 0.0f, 4.0f, 0.0f, 2.0f}}};

    teams()[0].unit_heads_by_category[0] = units;
    building_head() = &building;
    projectile_head() = projectiles;
    strategy_map() = &strategy;
    const auto cleanup = [] {
        Swaves_ClearArchiveState();
        if (active_vortices) GLL_Destroy(active_vortices, VORTEX_free);
        active_vortices = nullptr;
        projectile_head() = nullptr;
        building_head() = nullptr;
        strategy_map() = nullptr;
        teams()[0] = {};
        Weapon_Close();
    };
    const auto check = [](bool condition, const char* label) {
        if (!condition) std::fprintf(stderr, "world: %s\n", label);
        return condition;
    };
    std::string error;
    const auto capture = [&](Snapshot& snapshot) {
        if (Capture(snapshot, error)) return true;
        std::fprintf(stderr, "capture: %s\n", error.c_str());
        return false;
    };
    Snapshot base{}, actual{};
    if (!check(Swaves_ApplyArchive(wave) && VORTEX_ApplyArchive(vortex), "setup effects") ||
        !capture(base)) {
        cleanup();
        return false;
    }
    const auto* cursor = active_vortices->current;
    bool ok = capture(actual) && check(Same(base, actual) && active_vortices->current == cursor &&
        active_vortices->position == 1 && units[0].path.count == 1 &&
        units[0].path.tail == &path && units[0].next == &units[1] &&
        projectiles[0].next == &projectiles[1], "repeated capture mutated state");

    relocated[0] = units[0];
    relocated[1] = units[1];
    relocated[1].next = &relocated[0];
    relocated[0].next = nullptr;
    relocated[0].flags ^= 4u;
    relocated[0].group_flags[0] = 1;
    relocated[0].visibility[0] = 1;
    relocated[0].path = {&relocated_path, &relocated_path, 1, 7, 9};
    relocated_part = part;
    relocated_part.owner = &relocated[0];
    relocated_part.frame_fixed = 7;
    relocated[0].primary_part = &relocated_part;
    relocated_building = building;
    relocated_building.disable_flags = 1;
    relocated_building.builder = &relocated[1];
    relocated_projectiles[0] = projectiles[0];
    relocated_projectiles[1] = projectiles[1];
    relocated_projectiles[0].next = nullptr;
    relocated_projectiles[0].owner.pointer = nullptr;
    relocated_projectiles[0].smoke_time = 8;
    relocated_projectiles[1].next = &relocated_projectiles[0];
    relocated_ai = ai;
    relocated_strategy.teams[0] = &relocated_ai;
    teams()[0].unit_heads_by_category[0] = &relocated[1];
    teams()[0].palette_colour = 9;
    building_head() = &relocated_building;
    projectile_head() = &relocated_projectiles[1];
    strategy_map() = &relocated_strategy;
    wave.waves[0].angle = 11.0;
    wave.waves[0].nodes[0].frame = 19;
    vortex.entries[0].angle = 5.0f;
    ok &= check(Swaves_ApplyArchive(wave) && VORTEX_ApplyArchive(vortex), "relocate effects") &&
        capture(actual) && check(Same(base, actual), "relocation, traversal or presentation changed fingerprint");
    projectile_head() = &relocated_projectiles[0];
    ok &= capture(actual) && check(Same(base, actual), "detached vortex projectile changed fingerprint");
    projectile_head() = &relocated_projectiles[1];

    const auto changed = [&](std::size_t domain, const char* label) {
        if (!capture(actual)) return false;
        bool matches = actual.world != base.world;
        for (std::size_t i = 0; i < base.domains.size(); ++i)
            matches &= (actual.domains[i] != base.domains[i]) == (i == domain);
        return check(matches, label);
    };
    ++random_sync_seed();
    ok &= changed(0, "sync seed");
    --random_sync_seed();
    ++teams()[0].resources[0].supply;
    ok &= changed(1, "team resource");
    --teams()[0].resources[0].supply;
    --relocated[0].hp;
    ok &= changed(2, "unit HP");
    ++relocated[0].hp;
    --relocated_building.action_remaining_ticks;
    ok &= changed(3, "building progress");
    ++relocated_building.action_remaining_ticks;
    relocated_projectiles[0].velocity_x = std::nextafter(1.0f, 2.0f);
    ok &= changed(4, "one-ULP projectile velocity");
    relocated_projectiles[0].velocity_x = 1.0f;
    ++relocated_projectiles[0].target.position.x;
    ok &= changed(4, "projectile target");
    --relocated_projectiles[0].target.position.x;
    ++relocated_ai.balances[0];
    --relocated_ai.balances[1];
    ok &= changed(5, "same-total AI transfer");
    --relocated_ai.balances[0];
    ++relocated_ai.balances[1];
    ++relocated_ai.spending;
    ok &= changed(5, "AI spending");
    --relocated_ai.spending;
    ++wave.waves[0].nodes[0].lane;
    ok &= check(Swaves_ApplyArchive(wave), "update wave fixture") && changed(6, "wave lane");
    --wave.waves[0].nodes[0].lane;
    ++wave.waves[0].nodes[0].x;
    ok &= check(Swaves_ApplyArchive(wave), "update wave fixture") && changed(6, "wave point");
    --wave.waves[0].nodes[0].x;
    vortex.entries[0].scale = 3.0f;
    ok &= check(Swaves_ApplyArchive(wave) && VORTEX_ApplyArchive(vortex), "update vortex fixture") &&
        changed(6, "vortex scale");
    vortex.entries[0].scale = 2.0f;
    ok &= check(VORTEX_ApplyArchive(vortex), "restore vortex fixture");
    relocated[1].id = relocated[0].id;
    ok &= check(!Capture(actual, error) && error.find("duplicate active ID") != std::string::npos, "duplicate unit ID accepted");
    relocated[1].id = units[1].id;
    relocated_projectiles[1].id = relocated_projectiles[0].id;
    ok &= check(!Capture(actual, error) && error.find("duplicate active ID") != std::string::npos, "conflicting projectile ID accepted");
    relocated_projectiles[1].id = projectiles[1].id;
    relocated_projectiles[0].velocity_y = std::numeric_limits<float>::infinity();
    ok &= check(!Capture(actual, error) && error.find("projectile 12: velocity_y") != std::string::npos, "infinite velocity accepted");
    relocated_projectiles[0].velocity_y = 0.0f;
    ok &= capture(actual) && check(Same(base, actual), "restored world differs");
    cleanup();
    return ok;
}

std::vector<dk::world_sync::Sample> samples;

void Receive(const dk::world_sync::Sample& sample) { samples.push_back(sample); }

bool Window()
{
    using namespace dk;
    using namespace dk::world_sync;
    const auto check = [](bool condition, const char* text) {
        if (!condition) std::fprintf(stderr, "window: %s\n", text);
        return condition;
    };
    const auto run = [](bool transient, bool different_command, std::uint8_t hole) {
        timer_cycles() = 0;
        samples.clear();
        SetSink(Receive);
        Begin(2);
        const auto initial = Seal();
        for (unsigned cycle = 1; cycle <= 4; ++cycle) {
            timer_cycles() = cycle;
            teams()[0].credits = transient && cycle == 2 ? 10 : 0;
        }
        Observe(Stage::dispatch);
        const auto empty = Seal();
        timer_cycles() = timer_cycles() + 1u;
        ORDER move{};
        move.type = 3;
        move.command = 6;
        move.payload[1] = hole;
        move.payload[2] = different_command ? 8 : 9;
        RecordOrder(move);
        ORDER selection{};
        UNIT_LIST_NODE node{{nullptr, 42}, nullptr};
        selection.type = 1;
        selection.selected_units = {1, &node, &node};
        RecordOrder(selection);
        Observe(Stage::dispatch);
        const auto commands = Seal();
        End();
        return std::array{initial, empty, commands};
    };
    const auto base = run(false, false, 0);
    const auto base_samples = samples;
    bool ok = check(Healthy() && base[0].round == 2 && base[0].cycle == 0 &&
        base[1].round == 3 && base[1].cycle == 4 && base[2].round == 4 &&
        base[2].cycle == 5 && base_samples.size() == 3, "window boundaries");
    ok &= check(base_samples.size() == 3 && base_samples[0].stage == Stage::initial &&
        base_samples[1].stage == Stage::dispatch && base_samples[2].stage == Stage::dispatch &&
        base_samples[1].commands == Writer{}.Value() && base_samples[2].commands != Writer{}.Value(),
        "initial, empty and multi-order samples");
    const auto transient = run(true, false, 0);
    ok &= check(base[0].hash == transient[0].hash && base[1].hash == transient[1].hash &&
        base[2].hash == transient[2].hash, "transient state changed a round boundary hash");
    const auto holes = run(false, false, 0xff);
    const auto changed = run(false, true, 0);
    ok &= check(base[2].hash == holes[2].hash && base[2].hash != changed[2].hash,
        "command semantic byte coverage");

    timer_cycles() = UINT32_MAX;
    SetSink(Receive);
    Begin(UINT32_MAX);
    ok &= check(Seal().round == UINT32_MAX, "initial near wrap");
    const auto before_wait = samples.size();
    timer_cycles() = timer_cycles() + 1u;
    ok &= check(Active() && samples.size() == before_wait, "advancing a cycle adds no samples");
    Observe(Stage::dispatch);
    const auto wrapped = Seal();
    ok &= check(Healthy() && wrapped.round == 0 && wrapped.cycle == 0, "round/cycle wrap");
    End();
    const auto after_end = samples.size();
    Observe(Stage::dispatch);
    RecordOrder(ORDER{});
    ok &= check(!Active() && samples.size() == after_end, "ended observer still active");

    UNIT invalid{};
    teams()[0].unit_head = &invalid;
    Begin(99);
    ok &= check(!Healthy(), "invalid snapshot did not fail");
    teams()[0].unit_head = nullptr;
    End();
    timer_cycles() = 0;
    Begin(2);
    ok &= check(Healthy() && Seal().round == 2, "begin did not clear failed session");
    Observe(Stage::dispatch);
    const auto zero_acts = Seal();
    ok &= check(Healthy() && zero_acts.round == 3 && zero_acts.cycle == 0, "zero-cycle dispatch");
    for (unsigned round = 4; round < 1030; ++round) {
        timer_cycles() = timer_cycles() + 180u;
        Observe(Stage::dispatch);
        const auto sealed = Seal();
        if (!check(Healthy() && sealed.round == round && sealed.cycle == timer_cycles(),
                   "180-cycle dispatch and bounded ring wrap")) {
            ok = false;
            break;
        }
    }
    End();

    timer_cycles() = 0;
    Begin(2);
    Seal();
    timer_cycles() = 181;
    Observe(Stage::dispatch);
    ok &= check(!Healthy(), "accepted a 181-cycle jump");
    End();

    Begin(2);
    Seal();
    Observe(Stage::dispatch);
    ok &= check(Healthy(), "first dispatch rejected");
    Observe(Stage::dispatch);
    ok &= check(!Healthy(), "accepted duplicate dispatch");
    End();

    Begin(2);
    Seal();
    ok &= check(Seal().hash == 0 && !Healthy(), "sealed an empty window");
    End();

    Begin(2);
    Seal();
    Observe(Stage::dispatch);
    timer_cycles() = timer_cycles() + 1u;
    ok &= check(Seal().hash == 0 && !Healthy(), "sealed a stale window");
    End();
    return ok;
}

bool AIArithmetic()
{
    using namespace dk;
    const auto check = [](bool condition, const char* text) {
        if (!condition) std::fprintf(stderr, "ai: %s\n", text);
        return condition;
    };
    AI_TEAM ai{};
    STRATEGY_MAP state{};
    auto* const previous_strategy = strategy_map();
    strategy_map() = &state;
    state.teams[0] = &ai;
    ai.budget_weights[1] = 30;
    ai.budget_weights[2] = 70;
    ai.budget_total = 100.0f;
    ai.credit_distribution = 1;
    ai.balances[0] = 1000;
    ai.balances[1] = 300;
    ai.balances[2] = 700;
    AIBuild_CreditSubtract(0, 0);
    bool ok = check(ai.balances[0] == 1000 && ai.balances[1] == 300 && ai.balances[2] == 700, "zero spend");
    AIBuild_CreditSubtract(0, 350);
    ok &= check(ai.balances[0] == 650 && ai.balances[1] == 194 && ai.balances[2] == 456 &&
                ai.balances[1] + ai.balances[2] == ai.balances[0], "30/70 conservation and remainder order");
    ai.balances[0] = ai.balances[2] = 700;
    ai.balances[1] = 0;
    AIBuild_CreditSubtract(0, 350);
    ok &= check(ai.balances[0] == 350 && ai.balances[1] == 0 && ai.balances[2] == 350, "skip zero balance");
    ai.balances[0] = 2;
    ai.balances[1] = ai.balances[2] = 1;
    AIBuild_CreditSubtract(0, 1);
    ok &= check(ai.balances[0] == 1 && ai.balances[1] == 0 && ai.balances[2] == 1, "minimum one");
    ai.balances[1] = ai.balances[2] = 0;
    const int remainder = AIBuild_CreditAddProportional(&ai, 350);
    ok &= check(!remainder && ai.balances[1] == 105 && ai.balances[2] == 245, "multiply before divide");
    ai.budget_total = 1.0f;
    ai.budget_weights[1] = 1;
    ai.budget_weights[2] = ai.balances[1] = 0;
    ok &= check(AIBuild_CreditAddProportional(&ai, 16777217) == 1 && ai.balances[1] == 16777216,
                "distribution rounds to binary32 before arithmetic");

    const std::array saved_types{unit_types()[0], unit_types()[1], unit_types()[2]};
    const int saved_count = unit_type_count();
    unit_type_count() = 3;
    for (int i = 0; i < unit_type_count(); ++i) {
        auto& type = unit_types()[i];
        type = {};
        type.index = i;
        type.prerequisite_id = static_cast<std::uint16_t>(i + 1);
        if (i) type.makers[0] = 1;
    }
    PREREQ_Init();
    AIBuild_ConstructionNew(0);
    const auto maker = unit_types()[0].prerequisite_id;
    const auto first = unit_types()[1].prerequisite_id;
    const auto second = unit_types()[2].prerequisite_id;
    PREREQ_Add(maker, 0);
    PREREQ_Add(first, 0);
    PREREQ_Add(second, 0);
    PREREQ_Add(second, 0);

    AI_PRIORITY_NODE nodes[]{{first, 0, 3, 1}, {second, 0, 3, 2}};
    AI_PRIORITY_LEVEL level{0, 0, 2, nodes};
    const auto ratio = [&](auto generate, int expect, int kind) {
        ai.build_queue.count = 0;
        return generate(&ai, &level, 5) == 1 && ai.build_queue.count == 1 &&
               ai.build_queue.nodes[0].id == expect && ai.build_queue.nodes[0].kind == kind &&
               ai.build_queue.nodes[0].account == 5 && ai.build_queue.nodes[0].count == 1;
    };
    ok &= check(ratio(AIBuildListGeneratePriorityLevel_RATIO_TO_HAVE, first, 3), "ratio to have 1/3 vs 2/3");
    ok &= check(ratio(AIBuildListGeneratePriorityLevel_RATIO_TO_BUILD, first, 2), "ratio to build 1/3 vs 2/3");
    nodes[1].count = 6;
    ok &= check(ratio(AIBuildListGeneratePriorityLevel_RATIO_TO_HAVE, second, 3), "ratio to have tie");
    ok &= check(ratio(AIBuildListGeneratePriorityLevel_RATIO_TO_BUILD, second, 2), "ratio to build tie");
    nodes[0].count = nodes[1].count = 1;
    nodes[0].third = 16777216;
    nodes[1].third = 16777217;
    ok &= check(ratio(AIBuildListGeneratePriorityLevel_RATIO_TO_BUILD, second, 2), "ratio binary32 store tie");

    PREREQ_Remove(first, 0);
    AIP profile{};
    ai.profile = &profile;
    const auto matches = [&](float weight, int expected) {
        ai.build_queue.count = 0;
        profile.enemy_weight[1] = weight;
        AIBuild_BuildListGenerateUnitMatching(&ai);
        return expected ? ai.build_queue.count == 1 && ai.build_queue.nodes[0].id == first &&
                          ai.build_queue.nodes[0].count == expected
                        : ai.build_queue.count == 0;
    };
    ok &= check(matches(std::nextafter(0.5f, 0.0f), 0) && matches(0.5f, 1) &&
                matches(std::nextafter(0.5f, 1.0f), 1) && matches(-1.5f, 0), "enemy weight half-integer and negative");

    AIBuild_ConstructionDelete(0);
    PREREQ_Done();
    for (std::size_t i = 0; i < saved_types.size(); ++i) unit_types()[i] = saved_types[i];
    unit_type_count() = saved_count;
    strategy_map() = previous_strategy;

    std::feclearexcept(FE_ALL_EXCEPT);
    ok &= check(ftol_low_word(-0x1p63) == 0 && !std::fetestexcept(FE_INVALID), "negative endpoint is valid");
    ok &= check(ftol_low_word(std::nextafter(0x1p63, 0.0)) == -1024, "positive endpoint predecessor");
    ok &= check(ftol_low_word(0x1p63) == 0 && std::fetestexcept(FE_INVALID), "positive endpoint is invalid");
    std::feclearexcept(FE_ALL_EXCEPT);
    ok &= check(ftol_low_word(std::nextafter(-0x1p63, -std::numeric_limits<double>::infinity())) == 0 &&
                std::fetestexcept(FE_INVALID), "negative endpoint predecessor is invalid");
    std::feclearexcept(FE_ALL_EXCEPT);
    return ok;
}

bool Math()
{
    using namespace dk::sim_math;
    constexpr double pi = 0x1.921fb54442d18p+1;
    constexpr double inf = std::numeric_limits<double>::infinity();
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr std::uint64_t qnan = 0x7ff8000000000000ull;
    const auto check = [](const char* label, double value, std::uint64_t fixed,
                          std::uint64_t independent = 0) {
        const auto actual = std::bit_cast<std::uint64_t>(value);
        const auto ulps = actual < independent ? independent - actual : actual - independent;
        if (actual == fixed && (!independent || ulps <= 2)) return true;
        std::fprintf(stderr, "%s: expected %016llx, got %016llx\n", label,
                     static_cast<unsigned long long>(fixed), static_cast<unsigned long long>(actual));
        return false;
    };
    bool ok = check("atan(+0)", Atan(0), 0);
    ok &= check("atan(-0)", Atan(-0.0), 0x8000000000000000ull);
    ok &= check("atan(NaN)", Atan(nan), qnan);
    // Independent ordinary references use 120-decimal-digit Taylor series
    // and Machin's formula; power uses Decimal exponentiation.
    struct Unary { double x; std::uint64_t fixed, reference; };
    constexpr Unary atan[] = {
        {1.0, 0x3fe921fb54442d18ull, 0x3fe921fb54442d18ull},
        {0x1.bffffffffffffp-2, 0x3fda64eec3cc23fcull, 0x3fda64eec3cc23fcull},
        {0x1.cp-2, 0x3fda64eec3cc23fdull, 0x3fda64eec3cc23fdull},
        {0x1.c000000000001p-2, 0x3fda64eec3cc23feull, 0x3fda64eec3cc23feull},
        {0x1.2ffffffffffffp+0, 0x3febde70ed439fe6ull, 0x3febde70ed439fe6ull},
        {0x1.3p+0, 0x3febde70ed439fe7ull, 0x3febde70ed439fe7ull},
        {0x1.3000000000001p+0, 0x3febde70ed439fe8ull, 0x3febde70ed439fe8ull},
    };
    for (const auto& test : atan) ok &= check("atan reduction", Atan(test.x), test.fixed, test.reference);
    ok &= check("atan2(+0,+0)", Atan2(0, 0), 0);
    ok &= check("atan2(-0,+0)", Atan2(-0.0, 0), 0x8000000000000000ull);
    ok &= check("atan2(+0,-0)", Atan2(0, -0.0), 0x400921fb54442d18ull);
    ok &= check("atan2(-0,-0)", Atan2(-0.0, -0.0), 0xc00921fb54442d18ull);
    ok &= check("atan2(+1,0)", Atan2(1, 0), 0x3ff921fb54442d18ull);
    ok &= check("atan2(-1,0)", Atan2(-1, 0), 0xbff921fb54442d18ull);
    ok &= check("atan2(inf,inf)", Atan2(inf, inf), 0x3fe921fb54442d18ull);
    ok &= check("atan2(-inf,-inf)", Atan2(-inf, -inf), 0xc002d97c7f3321d2ull);
    ok &= check("atan2(-1,inf)", Atan2(-1, inf), 0x8000000000000000ull);
    ok &= check("atan2(small,+2)", Atan2(0x1p-65, 2), 0x3bd0000000000000ull, 0x3bd0000000000000ull);
    ok &= check("atan2(-small,-2)", Atan2(-0x1p-65, -2), 0xc00921fb54442d18ull, 0xc00921fb54442d18ull);
    ok &= check("atan2(1,-1)", Atan2(1, -1), 0x4002d97c7f3321d2ull, 0x4002d97c7f3321d2ull);
    ok &= check("cos(+0)", Cos(0), 0x3ff0000000000000ull);
    ok &= check("sin(-0)", Sin(-0.0), 0x8000000000000000ull);
    ok &= check("cos(inf)", Cos(inf), qnan);
    ok &= check("sin(-inf)", Sin(-inf), qnan);
    struct Trig { double x; std::uint64_t sin_bits, cos_bits, cos_reference = 0; };
    constexpr Trig trig[] = {
        {0x1.921fb54442d17p-1, 0x3fe6a09e667f3bccull, 0x3fe6a09e667f3bceull, 0x3fe6a09e667f3bcdull},
        {pi / 4, 0x3fe6a09e667f3bccull, 0x3fe6a09e667f3bcdull},
        {0x1.921fb54442d19p-1, 0x3fe6a09e667f3bcdull, 0x3fe6a09e667f3bccull},
        {pi / 2, 0x3ff0000000000000ull, 0x3c91a62633145c07ull},
        {pi, 0x3ca1a62633145c07ull, 0xbff0000000000000ull},
        {3 * pi / 2, 0xbff0000000000000ull, 0xbcaa79394c9e8a0aull},
        {2 * pi, 0xbcb1a62633145c07ull, 0x3ff0000000000000ull},
        {0x1.921faffffffffp+20, 0xbfd4b02e5c25af00ull, 0x3fee483125700ac3ull},
        {0x1.921fb00000000p+20, 0xbfd4b02e5be91e9eull, 0x3fee4831257a62daull},
        {1e20, 0xbfe4a5e605fd6450ull, 0x3fe872720fc60d3dull},
    };
    for (const auto& test : trig) {
        ok &= check("sin reduction", Sin(test.x), test.sin_bits, test.sin_bits);
        ok &= check("cos reduction", Cos(test.x), test.cos_bits,
                    test.cos_reference ? test.cos_reference : test.cos_bits);
    }
    struct Power { double x, y; std::uint64_t bits; };
    constexpr Power powers[] = {
        {2, -3, 0x3fc0000000000000ull},
        {2, 0.5, 0x3ff6a09e667f3bcdull},
        {2, 0.3, 0x3ff3b2c47bff8329ull},
        {0.5, -2.25, 0x401306fe0a31b715ull},
        {-2, 5, 0xc040000000000000ull},
        {-1.25, 4, 0x4003880000000000ull},
        {2, -1074, 1},
    };
    for (const auto& test : powers) ok &= check("pow finite", Pow(test.x, test.y), test.bits, test.bits);
    ok &= check("pow(-0,3)", Pow(-0.0, 3), 0x8000000000000000ull);
    ok &= check("pow(-0,-3)", Pow(-0.0, -3), 0xfff0000000000000ull);
    ok &= check("pow(-0,0.5)", Pow(-0.0, 0.5), 0);
    ok &= check("pow(-inf,-3)", Pow(-inf, -3), 0x8000000000000000ull);
    ok &= check("pow(0.5,-inf)", Pow(0.5, -inf), 0x7ff0000000000000ull);
    ok &= check("pow(-1,inf)", Pow(-1, inf), 0x3ff0000000000000ull);
    ok &= check("pow(1,NaN)", Pow(1, nan), 0x3ff0000000000000ull);
    ok &= check("pow(NaN,0)", Pow(nan, 0), 0x3ff0000000000000ull);
    ok &= check("pow(-2,0.5)", Pow(-2, 0.5), qnan);
    ok &= check("pow(-1,0.5)", Pow(-1, 0.5), qnan);
    return ok;
}

bool Trajectories(const char* packed)
{
    using namespace dk;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) {
        std::fprintf(stderr, "trajectories: need the staged PE: %s\n", error.c_str());
        return false;
    }
#else
    (void)packed;
#endif
    const auto check = [](bool condition, const char* text) {
        if (!condition) std::fprintf(stderr, "trajectories: %s\n", text);
        return condition;
    };
    const auto angle = [](float x, float y) {
        const VECTOR2 v{x, y};
        return Geom_VectorToAngle(&v);
    };
    bool ok = check(angle(1, 0) == 0 && angle(1, 1) == 0xe00001u && angle(1, -1) == 0x1fffffu,
                    "frozen cardinal and diagonal vectors");
    Writer angles;
    for (int y = -588; y <= 588; ++y) {
        for (int x = -588; x <= 588; ++x) {
            const int magnitude = x * x + y * y;
            if (magnitude && magnitude <= 588 * 588)
                angles.U32(angle(static_cast<float>(x), static_cast<float>(y)));
        }
    }
    ok &= check(angles.Value() == 0x3add632e5cc1317cull, "integer-vector angle corpus");

    WEAPON_TYPE rocket{};
    rocket.kind = 1;
    rocket.field_68 = 1.0f;
    rocket.field_6C = 5.0f;
    rocket.field_70 = 0x20000;
    struct Homing { int start, end; float x, y; };
    constexpr Homing headings[] = {
        {0xff0000, 0x1010000, 12.5f, -10.125f},
        {0x10000, -0x10000, 12.5f, 10.125f},
        {0, -0x20000, -20.0f, 0.0f},
        {0xff0000, 0, 24.25f, 0.0f},
    };
    Writer homing;
    for (const auto& heading : headings) {
        PROJECTILE projectile{};
        projectile.type = &rocket;
        projectile.distance = 100;
        projectile.speed = 3;
        projectile.x = heading.x;
        projectile.y = heading.y;
        projectile.orientation = heading.start;
        Projectile_Update(&projectile);
        ok &= check(projectile.orientation == heading.end && projectile.speed == 4 &&
                    projectile.distance == 97, "homing wrap, half turn, step limit or acceleration");
        homing.U32(static_cast<std::uint32_t>(projectile.orientation));
        homing.F32(projectile.velocity_x);
        homing.F32(projectile.velocity_y);
    }
    ok &= check(homing.Value() == 0x7e557940598efeedull, "float homing corpus");

    struct Wave {
        int x, y, dx, dy;
        int nodes[5][2];
    };
    constexpr Wave waves[] = {
        {10, 0, 768, 0, {{240,241}, {239,235}, {240,248}, {240,224}, {239,258}}},
        {0, 10, 0, 768, {{240,241}, {247,243}, {232,240}, {256,240}, {223,242}}},
        {0, -10, 0, -768, {{240,241}, {231,243}, {248,240}, {224,240}, {255,242}}},
        {0, 0, 0, 768, {{240,241}, {247,243}, {232,240}, {256,240}, {223,242}}},
        {-5, 7, -446, 624, {{240,241}, {245,247}, {234,236}, {253,249}, {226,233}}},
        {7, 5, 624, 446, {{240,241}, {243,237}, {236,246}, {249,227}, {230,255}}},
    };
    WEAPON_TYPE shockwave{};
    shockwave.travel_limit = 24;
    shockwave.field_64 = 3;
    shockwave.field_68 = 5;
    shockwave.field_6C = 8;
    for (const auto& expected : waves) {
        PROJECTILE projectile{};
        projectile.type = &shockwave;
        projectile.impact_x = projectile.impact_y = 240;
        projectile.x = static_cast<float>(240 + expected.x);
        projectile.y = static_cast<float>(240 + expected.y);
        Random_SyncInit(0);
        Swave_Construct(&projectile);
        std::vector<world_sync::WaveView> captured;
        world_sync::CollectWaves(captured);
        if (check(captured.size() == 1, "wave list")) {
            const auto& wave = captured[0];
            ok &= check(wave.dx == static_cast<std::uint32_t>(expected.dx) &&
                        wave.dy == static_cast<std::uint32_t>(expected.dy) &&
                        wave.node_count == 5 && wave.speed == 768 && random_sync_seed() == 148821230,
                        "wave deltas, node count and synchronized RNG");
            constexpr int lanes[]{0, -1, 1, -2, 2};
            for (std::size_t i = 0; i < std::size(lanes); ++i) {
                const auto& node = wave.nodes[i];
                ok &= check(node.lane == lanes[i] &&
                            node.x == (static_cast<std::uint32_t>(expected.nodes[i][0]) << 8) &&
                            node.y == (static_cast<std::uint32_t>(expected.nodes[i][1]) << 8),
                            "wave lane offset");
            }
        } else {
            ok = false;
        }
        Swaves_ClearArchiveState();
    }

    map_width() = map_height() = 24;
    Line_Init();
    Mapgrid_Init();
    Region_Init();
    tactics_settings.sound_effect_radius = 12;
    Sound_ClearEffect(&rocket.impact_sound);
    Fog_DebugHide(1);
    PROJECTILE impact{};
    impact.type = &rocket;
    impact.owner.id = -1;
    impact.x = 244;
    impact.y = impact.impact_y = impact.impact_x = 240;
    impact.speed = 5;
    impact.distance = 20;
    projectile_head() = &impact;
    Projectile_Update(&impact);
    Fog_DebugHide(0);
    ok &= check(projectile_head() == nullptr && projectile_free() == &impact &&
                impact.impact_x == 244 && impact.impact_y == 240, "homing impact and retirement");
    projectile_free() = nullptr;

    Damage_Init();
    Damage_AddOffensiveClass(0);
    char defense[] = "mp";
    UNIT_TYPE probe_type{};
    probe_type.defense = static_cast<std::int8_t>(Damage_AddDefensiveClass(defense, 100, 0, 0));
    probe_type.damage_scale = probe_type.max_hp = 100;
    WEAPON_TYPE vortex_type{};
    vortex_type.kind = 2;
    vortex_type.ground = vortex_type.air = 1;
    vortex_type.offense = {0, 10, 0};
    PROJECTILE vortex{};
    vortex.type = &vortex_type;
    projectile_head() = &vortex;
    UNIT probes[3]{};
    constexpr int tiles[][2]{{10, 10}, {11, 10}, {11, 11}};
    for (unsigned i = 0; i < std::size(probes); ++i) {
        auto& unit = probes[i];
        unit.id = static_cast<int>(i);
        unit.flags = 2;
        unit.type = &probe_type;
        unit.hp = 100;
        unit.service_building.id = -1;
        unit.tile_x = tiles[i][0];
        unit.tile_y = tiles[i][1];
        map_rows()[unit.tile_y][unit.tile_x].unit_head = &unit;
    }
    const auto coverage = [&](int ticks, unsigned masks) {
        for (auto& probe : probes) probe.last_hit = 0;
        timer_cycles() = 1;
        if (!VORTEX_ApplyArchive({0, {{0, 125, 125, ticks, 0, 1, 0, 0}}})) return false;
        VORTEX_UpdateDamage();
        unsigned hit = 0;
        for (unsigned i = 0; i < std::size(probes); ++i)
            if (probes[i].last_hit == 1) hit |= 1u << i;
        return hit == masks;
    };
    ok &= check(coverage(381, 0) && coverage(379, 1) && coverage(350, 3) && coverage(345, 7) &&
                coverage(201, 7) && coverage(200, 7) && coverage(51, 7) && coverage(50, 7) &&
                coverage(10, 3) && coverage(9, 1), "vortex damage tile radius at growth/shrink boundaries");
    if (active_vortices) GLL_Destroy(active_vortices, VORTEX_free);
    active_vortices = nullptr;
    projectile_head() = nullptr;
    Damage_Close();
    Region_Shutdown();
    Mapgrid_Done();
    Line_Closedown();

    constexpr char expression_file[] = "mp-trajectories-expression.tmp";
    if (std::filesystem::exists(expression_file)) return false;
    {
        std::ofstream source(expression_file);
        source << "float fractions = 2.0 ^ 0.3;\nint wrapped = 65536 ^ 2;\n";
        source.close();
        if (!source) return false;
    }
    auto* parser = IParse_New_Domain();
    const int parsed = IParse_Parse_File(expression_file, parser);
    std::int32_t fraction_error = 0, wrap_error = 0;
    const double fraction = IParse_Get_Runtime_Float(parser, "fractions", &fraction_error);
    const int wrapped = IParse_Get_Runtime_Int(parser, "wrapped", &wrap_error);
    IParse_Trash_Domain(parser);
    const bool removed = std::filesystem::remove(expression_file);
    ok &= check(removed && !parsed && !fraction_error && !wrap_error &&
                std::bit_cast<std::uint32_t>(static_cast<float>(fraction)) == 0x3f9d9624u && wrapped == 0,
                "parsed real exponent and integer wrap");
    std::printf("trajectory corpus %016llx, homing %016llx\n",
                static_cast<unsigned long long>(angles.Value()), static_cast<unsigned long long>(homing.Value()));
    return ok;
}

bool Sync(const char* packed)
{
    using namespace dk;
    using namespace dk::world_sync;
    namespace fs = std::filesystem;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
#else
    (void)packed;
#endif
    const auto root = fs::current_path();
    fs::create_directory(root / "mp-sync-fixture");
    fs::current_path(root / "mp-sync-fixture");
    struct Restore { fs::path path; ~Restore() { fs::current_path(path); } } restore{root};
    NET_ROUND_set_interval(200);
    NET_SLOT_init();
    SyncStr_Init();
    const auto capture = [](bool divergent, Summary& sealed) {
        Orders_Init();
        timer_cycles() = 0;
        Tactics_SetGameSpeed(20);
        teams()[0].credits = 0;
        samples.clear();
        SetSink(Receive);
        Begin(2, true);
        net_round_number() = 2;
        if (!NET_ROUND_pack_orders()) {
            std::fprintf(stderr, "sync initial: %s\n", LastError().c_str());
            return false;
        }
        const auto initial = LastSealed();
        const auto* payload = NET_ROUND_get_outgoing()->bytes;
        if (initial.round != 2 || initial.cycle || !initial.hash ||
            round_wire::Read<std::uint64_t>(payload + round_wire::hash) != initial.hash) {
            std::fprintf(stderr, "sync initial metadata mismatch\n");
            return false;
        }
        for (unsigned cycle = 1; cycle <= 4; ++cycle) {
            timer_cycles() = cycle;
            if (divergent && cycle == 2) teams()[0].credits = 10;
            if (cycle == 3) Tactics_SetGameSpeed(30);
        }
        ORDER move{};
        move.type = 3;
        move.command = 6;
        RecordOrder(move);
        Observe(Stage::dispatch);
        net_round_number() = 3;
        if (!NET_ROUND_pack_orders()) {
            std::fprintf(stderr, "sync second round: %s\n", LastError().c_str());
            return false;
        }
        sealed = LastSealed();
        timer_cycles() = 5;
        Observe(Stage::dispatch);
        return Healthy() && Compare(sealed, sealed, 1, 1) && !Orders_HasSyncMismatch() &&
               sealed.cycle == 4 && round_wire::Read<std::uint32_t>(payload + round_wire::cycle) == 4 &&
               round_wire::Read<std::uint64_t>(payload + round_wire::hash) == sealed.hash;
    };
    const auto read = [](const char* path) {
        std::ifstream in(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto dump_directory = fs::current_path() / "runtime";
    fs::create_directory(dump_directory);
    const auto working_directory = dump_directory.string();
    if (working_directory.size() >= sizeof(tactics_save_state.working_directory)) return false;
    std::strcpy(tactics_save_state.working_directory, working_directory.c_str());
    const auto dump_path = (dump_directory / "listdump.log").string();
    fs::remove(dump_path);
    ORDER dump_order{};
    Orders_InterpretDumpLists(&dump_order);
    if (read(dump_path.c_str()).find("List dump") == std::string::npos) return false;
    const auto save = [](const char* path) {
        fs::remove(path);
        fs::rename("mp-sync.jsonl", path);
    };
    Summary clean{}, divergent{}, repeat{};
    if (!capture(false, clean)) return false;
    End();
    Orders_Close();
    if (!capture(true, divergent) || clean.hash == divergent.hash ||
        Compare(divergent, clean, 1, 1) || !Orders_HasSyncMismatch()) return false;
    const auto first = read("mp-sync.jsonl");
    if (samples.size() != 3 || samples[1].commands == Writer{}.Value()) return false;
    std::ostringstream expected;
    // The dump lists the failing sealed window before its predecessor.
    for (const auto& sample : {samples[1], samples[0]}) {
        expected << "{\"kind\":\"sample\",\"round\":" << sample.round << ",\"cycle\":" << sample.cycle
                 << ",\"stage\":\"" << (sample.stage == Stage::initial ? "initial" : "dispatch")
                 << "\",\"world\":\"" << std::hex << std::setfill('0') << std::setw(16) << sample.snapshot.world
                 << "\",\"commands\":\"" << std::setw(16) << sample.commands << "\",\"domains\":[";
        const char* separator = "";
        for (const auto hash : sample.snapshot.domains) {
            expected << separator << '"' << std::setw(16) << hash << '"';
            separator = ",";
        }
        expected << "]}\n" << std::dec;
    }
    expected << "{\"kind\":\"end\",\"samples\":2}\n";
    const auto header_end = first.find('\n');
    if (!first.starts_with("{\"kind\":\"mismatch\",\"schema\":1,\"slot\":1,\"team\":1,"
                           "\"round\":3,\"local_cycle\":4,\"remote_cycle\":4,") ||
        header_end == std::string::npos || first.substr(header_end + 1) != expected.str()) return false;
    ORDER crc_order{};
    crc_order.type = 0x17;
    crc_order.command = 4;
    round_wire::Write(crc_order.payload, SyncStr_CRC() ^ 1U);
    Orders_InterpretCheckSync(&crc_order);
    if (Compare(divergent, clean, 2, 2) || g_primary_orders.count != 1 ||
        read("mp-sync.jsonl") != first) {
        std::fprintf(stderr, "sync supplemental latch: dump bytes=%zu queued=%d\n", first.size(), g_primary_orders.count);
        return false;
    }
    save("divergent.jsonl");
    End();
    Orders_Close();
    if (!capture(false, repeat) || clean.hash != repeat.hash ||
        Compare(repeat, divergent, 0, 0) || !Orders_HasSyncMismatch()) return false;
    save("clean.jsonl");
    End();
    Orders_Close();
    if (!capture(false, repeat)) return false;
    Orders_InterpretCheckSync(&crc_order);
    if (!Orders_HasSyncMismatch() || g_primary_orders.count != 1 ||
        read("mp-sync.jsonl").find("\"remote_cycle\":null") == std::string::npos) return false;
    const auto legacy = read("mp-sync.jsonl");
    Compare(repeat, divergent, 1, 1);
    if (g_primary_orders.count != 1 || read("mp-sync.jsonl") != legacy) return false;
    save("legacy.jsonl");
    End();
    Orders_Close();
    return true;
}

bool Wire(const char* packed)
{
    using namespace dk;
    namespace wire = dk::round_wire;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
#else
    (void)packed;
#endif
    const auto check = [](bool ok, const char* text) {
        if (!ok) std::fprintf(stderr, "wire: %s\n", text);
        return ok;
    };
    const auto frame = [](std::uint32_t round, std::uint32_t cycle, std::uint64_t digest,
                          std::span<const std::uint8_t> orders) {
        std::vector<std::uint8_t> bytes(wire::header + orders.size());
        wire::Write(bytes.data() + wire::tag_offset, wire::tag);
        wire::Write(bytes.data() + wire::round_offset, round);
        wire::Write(bytes.data() + wire::payload_offset + wire::count, static_cast<std::uint32_t>(orders.size()));
        wire::Write(bytes.data() + wire::payload_offset + wire::cycle, cycle);
        wire::Write(bytes.data() + wire::payload_offset + wire::hash, digest);
        std::ranges::copy(orders, bytes.begin() + wire::header);
        return bytes;
    };
    const auto empty = frame(UINT32_MAX, 20, 0x1122334455667788ull, {});
    std::array<std::uint8_t, wire::capacity> max{};
    max[0] = 1;
    max[1] = 53;
    max[215] = 0x18;
    max[216] = 2;
    const auto maximal = frame(0, 24, 0x8877665544332211ull, max);
    auto wrong_count = empty;
    wrong_count[wire::payload_offset + wire::count] = 1;
    auto wrong_tag = empty;
    wrong_tag[0] = 0;
    const std::uint8_t short_header[]{1, 0}, short_id[]{1, 1, 0, 1, 2, 3};
    const std::uint8_t bad_type[]{72, 0, 0}, bad_team[]{0, 0, 9}, bad_width[]{0x17, 0, 0};
    const std::array<std::uint8_t, 10> legacy{0x52, 0x4f};
    bool ok = check(wire::Validate(empty) && maximal.size() == 242 && wire::Validate(maximal) &&
                    !wire::Validate(wrong_count) && !wire::Validate(wrong_tag) && !wire::Validate(legacy) &&
                    !wire::Validate(std::span(maximal).first(maximal.size() - 1)), "frame lengths and tag");
    for (const std::span<const std::uint8_t> orders : {
             std::span<const std::uint8_t>(short_header), std::span<const std::uint8_t>(short_id),
             std::span<const std::uint8_t>(bad_type), std::span<const std::uint8_t>(bad_team),
             std::span<const std::uint8_t>(bad_width)}) {
        ok &= check(!wire::Validate(frame(0, 24, 0, orders)), "invalid order");
    }

    constexpr std::uint16_t host = 0x1234, peer = 0x4321;
    NET_SLOT_init();
    net_console_is_host() = 1;
    NET_SLOT_console_set_slot(0);
    NET_SLOT_set_type(0, 1);
    NET_SLOT_set_ID(0, host);
    NET_SLOT_set_start(0, 0);
    NET_SLOT_set_type(1, 1);
    NET_SLOT_set_ID(1, peer);
    NET_SLOT_set_start(1, 1);
    ::dk::net_host_id = host;
    net_console_player_id() = host;
    NET_ROUND_init();
    net_round_number() = UINT32_MAX;
    const std::uint8_t takeover[]{wire::takeover, 0, 1};
    const auto host_only = frame(UINT32_MAX, 20, 0, takeover);
    ok &= check(!NET_handler_round(peer, frame(UINT32_MAX, 20, 0, std::array<std::uint8_t, 3>{wire::takeover, 0, 0})) &&
                !NET_handler_round(peer, wrong_count) && !NET_ROUND_get_recv(1) &&
                NET_handler_round(host, host_only), "cross-team takeover and invalid peer frame");
    ok &= check(NET_handler_round(peer, maximal) && NET_ROUND_get_future(1) && !NET_ROUND_get_recv(1) &&
                NET_handler_round(peer, frame(0, 25, 0, {})) &&
                NET_handler_round(peer, empty) && NET_handler_round(peer, empty) &&
                NET_handler_round(peer, frame(UINT32_MAX, 21, 0, {})) &&
                wire::Read<std::uint64_t>(net_round_incoming()[1].bytes + wire::hash) == 0x1122334455667788ull &&
                net_round_incoming()[1].bytes[wire::orders] == 0, "future-first, duplicate and zero padding");
    NET_ROUND_progress();
    ok &= check(net_round_number() == 0 && NET_ROUND_get_recv(1) && !NET_ROUND_get_future(1) &&
                NET_handler_round(peer, empty) &&
                wire::Read<std::uint64_t>(net_round_incoming()[1].bytes + wire::hash) == 0x8877665544332211ull,
                "wrap promotion and stale frame");
    NET_ROUND_pack_orders();
    NET_send_round();
    ok &= check(NET_ROUND_get_recv(0) && NET_ROUND_complete() &&
                std::memcmp(NET_ROUND_get_outgoing(), &net_round_incoming()[0], sizeof(NET_ROUND_PAYLOAD)) == 0,
                "identical owned local echo");
    NET_ROUND_progress();
    const std::uint8_t valid_order[]{0x17, 4, 0, 0, 0, 0, 0};
    NET_handler_round(host, frame(1, 25, 0, valid_order));
    NET_ROUND_PAYLOAD malformed{};
    wire::Write(malformed.bytes + wire::count, std::uint32_t{1});
    NET_ROUND_recv(peer, 1, &malformed);
    ok &= check(NET_ROUND_complete() && !NET_ROUND_unpack_orders() && !order_queue().count,
                "preflight rejects entire exchange before queuing");

    auto add_selection = [](int from, int count) {
        auto* order = Orders_AllocOrder(1, 12, 0);
        Units_ListInit(&order->selected_units);
        for (int i = 0; i < count; ++i) Units_ListAppend(&order->selected_units, nullptr, from + i);
        Orders_Add(&g_primary_orders, order);
    };
    const auto* outgoing = NET_ROUND_get_outgoing();
    std::array<std::uint8_t, wire::capacity> payload{};
    add_selection(-7, 1);
    ok &= check(NET_ROUND_push_order(payload.data(), 8) == 7 &&
                wire::Read<std::int32_t>(payload.data() + 3) == -7, "selection at exact budget");
    add_selection(0, 0);
    ok &= check(NET_ROUND_push_order(payload.data(), wire::packing_budget) == 3 && payload[1] == 0,
                "empty selection");
    add_selection(-60, 120);
    Orders_Add(&g_primary_orders, Orders_AllocOrder(2, 0, 0));
    int next_id = -60;
    for (const int count : {53, 53, 14}) {
        NET_ROUND_pack_orders();
        const auto length = wire::Read<std::uint32_t>(outgoing->bytes);
        const auto* orders = outgoing->bytes + wire::orders;
        ok &= check(length == 3u + 4u * count + (count == 14 ? 3u : 0u) &&
                    orders[1] == count && !wire::OrdersError({orders, length}) && orders[length] == 0,
                    "selection fragmentation and deferred tail");
        NET_ROUND_pop_order(0, orders);
        auto* decoded = Orders_Get(&order_queue());
        if (!check(decoded && decoded->command == 12 && decoded->selected_units.count == count,
                   "internal selection size and list count")) return false;
        for (auto* node = decoded->selected_units.head; node; node = node->next)
            ok &= check(node->handle.id == next_id++, "symmetric raw selection IDs");
        Orders_FreeOrder(decoded);
    }
    ok &= check(!g_primary_orders.count && next_id == 60, "all fragments drained");
    NET_ROUND_done();
    Orders_FreeOrdersList(order_free());
    order_free() = nullptr;
    Units_FlushUnitIdAvailList();
    return ok;
}

bool Lobby(const char* packed)
{
    using namespace dk;
    namespace fs = std::filesystem;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) return false;
    net_compat::Initialize();
#else
    (void)packed;
#endif
    constexpr char scratch[] = "mp-lobby-fixture";
    if (!fs::create_directory(scratch)) return false;
    const auto ok = [&] {
        const auto write = [](const fs::path& path, const auto& bytes) {
            std::ofstream file(path, std::ios::binary);
            file.write(reinterpret_cast<const char*>(std::data(bytes)), sizeof(bytes));
            file.close();
            return bool(file);
        };
        fs::create_directory(fs::path(scratch) / "base");
        fs::create_directory(fs::path(scratch) / "expansion");
        auto& state = tactics_save_state;
        std::strcpy(state.original_definitions, "mp-lobby-fixture/base");
        std::strcpy(state.expansion_definitions, "mp-lobby-fixture/expansion");
        std::strcpy(state.ai_directory, scratch);
        std::strcpy(state.damage_file, "damage.txt");
        const auto base = fs::path(state.original_definitions) / state.damage_file;
        const auto expansion = fs::path(state.expansion_definitions) / state.damage_file;
        if (!write(base, std::array{'B', '\n'}) || !write(expansion, std::array{'E', '\n'})) return false;

        PackMan_Init();
        auto& pack_class = tactics_pack_classes[4];
        if (!PackMan_RegisterClass("lobby", &pack_class)) return false;
        constexpr std::array<std::uint32_t, 4> pack1{1196707650u, 12, 0, 1};
        constexpr std::array<std::uint32_t, 4> pack2{1196707650u, 12, 0, 2};
        const auto raw_crc = [](std::uint32_t crc, const auto& bytes) {
            for (const auto word : bytes) {
                for (unsigned shift = 0; shift < 32; shift += 8) {
                    crc ^= ((word >> shift) & 255) << 24;
                    for (int bit = 0; bit < 8; ++bit)
                        crc = (crc << 1) ^ ((crc >> 31) ? 0x04c11db7u : 0u);
                }
            }
            return crc;
        };
        if (PackMan_CRC_Class(&pack_class) != 0 ||
            !write(fs::path(scratch) / "one.pak", pack1) ||
            !PackMan_AddPackFile(scratch, "one.pak", &pack_class) ||
            PackMan_CRC_Class(&pack_class) != raw_crc(0, pack1) ||
            !write(fs::path(scratch) / "two.pak", pack2) ||
            !PackMan_AddPackFile(scratch, "two.pak", &pack_class) ||
            PackMan_CRC_Class(&pack_class) != raw_crc(raw_crc(0, pack2), pack1)) return false;

        constexpr int host_slot = 0, client_slot = 1;
        constexpr std::uint16_t host = 0x1234, client = 0x4321;
        if (!NET_SLOT_init()) return false;
        net_console_is_host() = 1;
        net_console_player_id() = host;
        ::dk::net_host_id = host;
        NET_SLOT_console_set_slot(host_slot);
        NET_SLOT_set_type(host_slot, 1);
        NET_SLOT_set_ID(host_slot, host);
        NET_SLOT_set_type(client_slot, 1);
        NET_SLOT_set_ID(client_slot, client);
        NET_CRC_request();
        if (!NET_CRC_generate()) return false;
        const auto local = network_player_checksums[host_slot];
        if (local[32] != net_compat::Current().combined || local[2] == 0 || local[11] == 0 ||
            local[2] == local[11]) return false;
        NET_handler_crc(0x5678, local.data()); // Unassigned peer cannot satisfy the wait.
        if (network_crc_received[client_slot] || NET_CRC_wait()) return false;

        std::set<std::string_view> messages;
        for (std::size_t field = 0; field < local.size(); ++field) {
            NET_CRC_request();
            if (network_crc_received[client_slot] || !NET_CRC_generate()) return false;
            auto remote = local;
            remote[field] ^= 1;
            NET_handler_crc(client, remote.data());
            const auto* message = NET_CRC_message(client_slot);
            if (!message || !std::string_view(message).ends_with(" mismatch.") ||
                !messages.insert(message).second || NET_CRC_message(client_slot) ||
                !NET_CRC_wait() || !NET_CRC_diff_slot(client_slot) || !NET_CRC_diff() ||
                NET_CRC_diff_default() != (field < 21 || field > 30)) {
                std::fprintf(stderr, "lobby field %zu failed\n", field);
                return false;
            }
            if ((field == 2 && std::string_view(message) != "Base: Damage mismatch.") ||
                (field == 11 && std::string_view(message) != "Expansion: Damage mismatch.")) return false;
        }
        NET_CRC_request();
        auto remote = local;
        remote[2] ^= 1;
        NET_handler_crc(client, remote.data());
        if (!NET_CRC_message(client_slot)) return false;
        NET_CRC_request();
        NET_handler_crc(client, remote.data());
        if (!NET_CRC_message(client_slot)) return false;

        if (!write(base, std::array{'X', '\n'})) return false;
        net_console_is_host() = 0;
        net_console_player_id() = client;
        NET_SLOT_console_set_slot(client_slot);
        if (NET_CRC_generate() || network_outgoing[0] != 0x43 || network_outgoing[1] != 0x41) return false;
        for (std::size_t field = 0; field < local.size(); ++field) {
            std::uint32_t word = 0;
            for (unsigned byte = 0; byte < 4; ++byte)
                word |= std::uint32_t(network_outgoing[2 + 4 * field + byte]) << (8 * byte);
            if ((word != local[field]) != (field == 2)) return false;
        }
        return true;
    }();
    PackMan_Done();
    fs::remove_all(scratch);
    if (!ok) std::fprintf(stderr, "lobby fixture failed\n");
    return ok;
}

bool Tables(const char* packed, bool detail)
{
    using namespace dk;
#ifdef DARKREIGN_RUNTIME_DATA
    std::string error;
    if (!packed || !original_data::LoadFromExecutable(packed, error)) {
        std::fprintf(stderr, "tables: need an accepted PE: %s\n", error.c_str());
        return false;
    }
#else
    (void)packed;
#endif
    net_compat::Initialize();
    const auto& result = net_compat::Current();
    const auto varied = net_compat::Compute(net_compat::kRevision + 1);
    if (!net_compat::TestEncoding() || result.tables != varied.tables ||
        result.combined == varied.combined || !result.tables || net_compat::RecordCount() != 11212) {
        std::fprintf(stderr, "tables: fixture, revision or inventory mismatch\n");
        return false;
    }
    if (detail) net_compat::DumpDigests(std::cout);
    else std::printf("{\"records\":%u,\"revision\":%u,\"tables\":\"%08x\",\"combined\":\"%08x\"}\n",
                     net_compat::RecordCount(), net_compat::kRevision, result.tables, result.combined);
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "codec")
        return Codec() ? 0 : 1;
    if (argc == 2 && std::string_view(argv[1]) == "world")
        return World() ? 0 : 1;
    if (argc == 2 && std::string_view(argv[1]) == "window")
        return Window() ? 0 : 1;
    if (argc == 2 && std::string_view(argv[1]) == "fp") {
        if (!dk::SimulationFPEnvironment()) {
            std::fprintf(stderr, "fp: nearest mode, unfused binary64 or gradual underflow failed\n");
            return 1;
        }
        bool ok = std::fesetround(FE_DOWNWARD) == 0 && !dk::SimulationFPEnvironment();
        ok &= std::fesetround(FE_TONEAREST) == 0 && dk::SimulationFPEnvironment();
        return ok ? 0 : 1;
    }
    if (argc == 2 && std::string_view(argv[1]) == "ai")
        return AIArithmetic() ? 0 : 1;
    if (argc == 2 && std::string_view(argv[1]) == "math")
        return Math() ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "trajectories")
        return Trajectories(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "lobby")
        return Lobby(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "wire")
        return Wire(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "sync")
        return Sync(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "recovery")
        return RecoveryCases(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "takeover")
        return TakeoverCases(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "events")
        return LoadingEventsCases(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if ((argc == 2 || argc == 3) && std::string_view(argv[1]) == "loading")
        return LoadingWorkerCases(argc == 3 ? argv[2] : nullptr) ? 0 : 1;
    if (argc >= 2 && argc <= 4 && std::string_view(argv[1]) == "tables") {
        const bool detail = std::string_view(argv[argc - 1]) == "--details";
        const auto* packed = argc - static_cast<int>(detail) == 3 ? argv[2] : nullptr;
        if (argc != 4 || detail) return Tables(packed, detail) ? 0 : 1;
    }
    std::fprintf(stderr, "usage: re-mp-tests codec|world|window|fp|ai|math|trajectories|tables|lobby|wire|sync|recovery|takeover|events|loading [packed-pe] [--details]\n");
    return 2;
}
