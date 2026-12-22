#include "sim/world_sync.h"
#include "sim/orders.h"

#include <fstream>
#include <chrono>
#include <iomanip>

#include "ai/ai.h"
#include "core/dk_globals.h"
#include "sim/weapon.h"
#include "world/path.h"

#include <algorithm>
#include <bit>
#include <climits>
#include <cmath>
#include <limits>
#include <cstring>
#include <string_view>

namespace dk::world_sync {

static_assert(CHAR_BIT == 8);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

void Writer::U8(std::uint8_t value)
{
    value_ = (value_ ^ value) * 1099511628211ull;
}

void Writer::U16(std::uint16_t value)
{
    U8(static_cast<std::uint8_t>(value));
    U8(static_cast<std::uint8_t>(value >> 8));
}

void Writer::U32(std::uint32_t value)
{
    U16(static_cast<std::uint16_t>(value));
    U16(static_cast<std::uint16_t>(value >> 16));
}

void Writer::U64(std::uint64_t value)
{
    U32(static_cast<std::uint32_t>(value));
    U32(static_cast<std::uint32_t>(value >> 32));
}

void Writer::F32(float value)
{
    U32(std::bit_cast<std::uint32_t>(value));
}

void Writer::F64(double value)
{
    U64(std::bit_cast<std::uint64_t>(value));
}

void Writer::Bytes(std::span<const std::byte> bytes)
{
    for (const auto byte : bytes)
        U8(std::to_integer<std::uint8_t>(byte));
}

Digest Writer::Value() const noexcept
{
    return value_;
}

namespace {

struct Scratch {
    std::vector<const UNIT*> units;
    std::vector<const PART*> parts;
    std::vector<const BUILDING*> buildings;
    std::vector<const PROJECTILE*> projectiles;
    std::vector<WaveView> waves;
    std::vector<VortexView> vortices;
};

struct Encoder {
    Writer writer;
    std::string& error;
    const char* kind;
    int id = 0;

    void Fail(const char* field) {
        if (error.empty())
            error = std::string(kind) + " " + std::to_string(id) + ": " + field;
    }

    template<class... T>
    void Words(T... values) { (writer.U32(static_cast<std::uint32_t>(values)), ...); }

    template<class T, std::size_t N>
    void Words(const T (&values)[N]) {
        for (auto value : values) Words(value);
    }

    void Float(float value, const char* field) {
        if (!std::isfinite(value)) Fail(field);
        else writer.F32(value);
    }

    template<class T>
    void OptionalID(const T* value) {
        writer.U8(value != nullptr);
        if (value) Words(value->id);
    }

    template<class T>
    void OptionalType(const T* value) {
        writer.U8(value != nullptr);
        if (value) Words(value->index);
    }

    void Target(const TARGET& target) {
        Words(target.kind);
        switch (target.kind) {
        case 0: break;
        case 1: Words(target.position.x, target.position.y); break;
        case 2: Words(target.unit.id); break;
        case 3: Words(target.building.id, target.tile_x, target.tile_y); break;
        default: Fail("invalid target kind"); break;
        }
    }

    void UnitList(const UNIT_LIST& list) {
        if (list.count < 0) { Fail("negative unit list count"); return; }
        Words(list.count);
        const auto* node = list.head;
        for (int i = 0; i < list.count; ++i) {
            if (!node) { Fail("short unit list"); return; }
            Words(node->handle.id);
            node = node->next;
        }
        if (node) Fail("long unit list");
    }
};

template<class T>
bool AppendChain(const T* head, std::vector<const T*>& out) {
    auto* fast = head;
    for (auto* node = head; node; node = node->next) {
        out.push_back(node);
        if (fast && fast->next) {
            fast = fast->next->next;
            if (fast == node->next) return false;
        } else {
            fast = nullptr;
        }
    }
    return true;
}

template<class T>
bool SortIDs(Encoder& e, std::vector<const T*>& entries, bool allow_shared = false) {
    std::ranges::sort(entries, {}, [](const T* entry) { return std::uint32_t(entry->id); });
    if (allow_shared)
        entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
    for (std::size_t i = 1; i < entries.size(); ++i) {
        if (entries[i - 1]->id != entries[i]->id) continue;
        e.id = entries[i]->id;
        e.Fail("duplicate active ID");
        return false;
    }
    return true;
}

void Path(Encoder& e, const PATH& path) {
    e.Words(path.count, path.last_x, path.last_y);
    auto* block = path.tail;
    const PathBlock* next = nullptr;
    const auto slots = static_cast<std::uint32_t>(std::extent_v<decltype(PathBlock::steps)>);
    for (auto remaining = path.count; remaining; --remaining) {
        if (!block || block->next != next) { e.Fail("invalid path block chain"); return; }
        const auto slot = (remaining - 1) % slots;
        // Path_Pop uses only the low two bits for each axis.
        e.writer.U8(block->steps[slot] & 15u);
        if (!slot) {
            next = block;
            block = block->previous;
        }
    }
    if (block || next != path.head) e.Fail("path count does not match blocks");
}

void Standing(Encoder& e, const StandingOrder& order) {
    const auto& d = order.data;
    e.Words(order.kind, order.time);
    switch (order.kind) {
    case 0: case 6: case 19: case 20: case 21: break;
    case 1:
        e.Target(d.attack.target);
        e.Words(d.attack.origin_x, d.attack.origin_y, d.attack.flags1, d.attack.flags2,
                d.attack.sub_range, d.attack.passes);
        break;
    case 2: case 3: e.Words(d.words[0], d.words[1], d.words[2], d.words[3]); break;
    case 4: {
        const auto& spy = d.spy;
        e.Words(spy.building.id, spy.command, spy.attempts);
        if (spy.command == 0 || spy.command == 1) e.Words(spy.x, spy.y);
        if (spy.command >= 2 && spy.command <= 4) e.Words(spy.eject_x, spy.eject_y, spy.eject_delay);
        if (spy.command == 3) {
            e.writer.U16(spy.prerequisite);
            e.Words(spy.duration, spy.remaining);
        }
        if (spy.command < 0 || spy.command > 4) e.Fail("invalid spy command");
        break;
    }
    case 5: e.Words(d.sabotage.building.id, d.sabotage.ticks, d.sabotage.attempts); break;
    case 7: case 8: e.Words(d.building.handle.id, d.building.arguments[0], d.building.arguments[1]); break;
    case 9:
        e.writer.U8(d.trail.starting != 0);
        e.Words(d.trail.mode, d.trail.value);
        e.writer.U8(d.trail.waypoint != nullptr);
        if (const auto* point = d.trail.waypoint)
            e.Words(point->action, point->x, point->y, point->delay);
        break;
    case 10: e.Words(d.unit.handle.id, d.unit.attempts); break;
    case 11: e.Words(d.building.handle.id, d.building.arguments[0]); break;
    case 12: case 17: e.Words(d.words[0]); break;
    case 13: case 14:
        e.Words(d.building.handle.id, d.building.arguments[0], d.building.arguments[1], d.building.arguments[2]);
        break;
    case 15: e.OptionalType(d.morph_overlay.type); e.Words(d.morph_overlay.delay); break;
    case 16: e.OptionalType(d.morph_unit.type); e.Words(d.morph_unit.team, d.morph_unit.delay); break;
    case 18: e.Words(d.words[0], d.words[1]); break;
    default: e.Fail("invalid standing order"); break;
    }
}

void Deferred(Encoder& e, const UNIT& unit) {
    const auto& d = unit.deferred_order;
    e.Words(d.kind, d.phase);
    // During unphase the original discriminant lives in phase until the unit is free.
    switch (unit.movement_order == 9 && !d.kind ? d.phase : d.kind) {
    case 0: case 1: case 7: case 8: case 9: break;
    case 2: case 4: e.Words(d.value); break;
    case 3: e.Words(d.move.x, d.move.y, d.move.group); break;
    case 5: case 6: e.Target(d.target); break;
    default: e.Fail("invalid deferred order"); break;
    }
}

void PartMode(Encoder& e, const PartState& part) {
    e.Words(part.mode, part.tick, part.weapon, part.once);
    switch (part.mode) {
    case 0: case 4: break;
    case 1: case 3: e.Words(part.target_angle); break;
    case 2: e.Target(part.target); break;
    default: e.Fail("invalid part mode"); break;
    }
}

void Unit(Encoder& e, const UNIT& u) {
    if (!u.type) { e.Fail("missing unit type"); return; }
    e.Words(u.id, u.type->index);
    e.writer.U8(u.team);
    e.Words(u.category, u.map_level, u.tile_x, u.tile_y, u.pixel_x, u.pixel_y, u.hp, u.idle_delay);
    // Unit flag 4 is the render blend toggle (Units_ToggleBlend / Units_UpdateRenderType).
    e.Words(u.flags & ~4u);
    e.Words(u.health_state);
    e.Words(u.last_hit, u.combat_state, u.home_building.id, u.pickup_building.id,
            u.service_building.id, u.pending_building.id);
    for (const auto& assigned : u.assigned_units) e.Words(assigned.id);
    e.Words(u.behavior);
    e.Words(u.default_behavior);
    e.Words(u.spy_cooldown, u.movement_order, u.movement_deadline);
    e.writer.U8(u.path_ready != 0);
    Path(e, u.path);
    Standing(e, u.current_order);
    Standing(e, u.next_order);
    Deferred(e, u);
    e.UnitList(u.targets);
}

void Building(Encoder& e, const BUILDING& b) {
    if (!b.type) { e.Fail("missing building type"); return; }
    e.Words(b.id, b.type->index, b.team, b.category, b.tile_x, b.tile_y, b.hp,
            b.health_flags, b.action_total_ticks, b.action_remaining_ticks);
    e.OptionalType(b.product);
    e.Words(b.production_words);
    e.Words(b.construction_flags, b.operational_flags, b.repairing, b.production_paused);
    for (const auto& r : b.resources) e.Words(r.production_percent, r.stored);
    e.Words(b.rally.x, b.rally.y, b.exit.x, b.exit.y, b.cluster.x, b.cluster.y);
    e.OptionalID(b.builder);
    for (const auto& id : b.occupants) e.Words(id.id);
    e.Words(b.service_unit.id);
    e.UnitList(b.held_units);
    const auto* q = b.waiting_units;
    e.writer.U8(q != nullptr);
    if (!q) return;
    if (q->occupied < 0 || q->occupied > static_cast<int>(std::size(q->front)) ||
        q->overflow.count < 0) { e.Fail("invalid waiting unit count"); return; }
    e.Words(q->occupied, q->overflow.count);
    for (int i = 0; i < q->occupied; ++i) e.Words(q->front[i].id.id, q->front[i].previous_order);
    auto* node = q->overflow.head;
    for (int i = 0; i < q->overflow.count; ++i) {
        const auto* entry = node ? static_cast<const BuildingQueueEntry*>(node->data) : nullptr;
        if (!entry) { e.Fail("short waiting unit overflow"); return; }
        e.Words(entry->id.id, entry->previous_order);
        node = node->next;
    }
    if (node) e.Fail("long waiting unit overflow");
}

void Projectile(Encoder& e, const PROJECTILE& p) {
    const int weapon = WeaponIndex(p.type);
    if (weapon < 0) { e.Fail("unregistered projectile weapon"); return; }
    e.Words(p.id, weapon, p.type->kind, p.owner.id);
    e.Target(p.target);
    e.Words(p.team);
    e.Float(p.distance, "distance");
    e.Float(p.impact_x, "impact_x");
    e.Float(p.impact_y, "impact_y");
    e.Float(p.velocity_x, "velocity_x");
    e.Float(p.velocity_y, "velocity_y");
    e.Float(p.unit_x, "unit_x");
    e.Float(p.unit_y, "unit_y");
    e.Float(p.x, "x");
    e.Float(p.y, "y");
    e.Float(p.speed, "speed");
    e.Words(p.orientation, p.persistent_count, p.persistent_time,
            p.offense.category, p.offense.base, p.offense.radius);
}

template<class T>
bool SortEffects(Encoder& e, std::vector<T>& effects) {
    for (const auto& value : effects)
        if (!value.projectile) { e.Fail("invalid effect list"); return false; }
    std::ranges::sort(effects, {}, [](const auto& value) { return std::uint32_t(value.projectile->id); });
    for (std::size_t i = 1; i < effects.size(); ++i) {
        if (effects[i - 1].projectile->id != effects[i].projectile->id) continue;
        e.id = effects[i].projectile->id;
        e.Fail("duplicate active effect ID");
        return false;
    }
    return true;
}

} // namespace

bool Capture(Snapshot& out, std::string& error)
{
    static Scratch scratch;
    error.clear();
    Snapshot captured{};
    const auto domain = [&](std::uint8_t tag, const char* kind, const auto& visit) {
        if (!error.empty()) return;
        Encoder e{{}, error, kind};
        e.writer.U8(tag);
        visit(e);
        captured.domains[tag - 1u] = e.writer.Value();
    };

    domain(1, "clock", [](Encoder& e) {
        e.Words(timer_cycles(), random_sync_seed(), next_id(), Projectile_GetNextID(),
                tactics_timing.network_interval);
        e.writer.U8(g_active_expansion_rules != 0);
    });
    domain(2, "team", [](Encoder& e) {
        e.Words(std::size(teams()));
        for (const auto& t : teams()) {
            e.Words(e.id++, t.type, t.group, t.side);
            e.Words(t.relations);
            e.Words(t.shared_vision);
            e.Words(t.credits, t.starting_credits);
            for (const auto& r : t.resources) e.Words(r.supply, r.usage, r.efficiency);
            e.Words(t.command_point_load, t.command_point_supply, t.command_point_capacity, t.command_point_percent);
            e.writer.U8(t.surrendered != 0);
            e.Words(t.won, t.unit_count, t.units_created, t.buildings_completed, t.unit_kills,
                    t.building_kills, t.unit_losses, t.building_losses);
            e.Words(t.resources_collected);
            e.Words(t.start.x, t.start.y, t.autonomy, t.tenacity, t.self_preservation,
                    t.emp_active, t.emp_cooldown, t.emp_next, t.power_spike, t.expansion_units);
        }
    });
    domain(3, "unit", [](Encoder& e) {
        auto& units = scratch.units;
        auto& parts = scratch.parts;
        units.clear();
        parts.clear();
        for (const auto& t : teams()) {
            if (!AppendChain(t.unit_head, units)) { e.Fail("cyclic off-map list"); return; }
            // Units_AddToMap moves the record from unit_head into a category list.
            for (auto* head : t.unit_heads_by_category)
                if (!AppendChain(head, units)) { e.Fail("cyclic on-map list"); return; }
        }
        if (!SortIDs(e, units)) return;
        e.Words(units.size());
        for (const auto* u : units) {
            e.id = u->id;
            Unit(e, *u);
            if (!AppendChain(u->primary_part, parts)) { e.Fail("cyclic part list"); return; }
        }
        e.kind = "part";
        if (!SortIDs(e, parts)) return;
        e.Words(parts.size());
        for (const auto* p : parts) {
            e.id = p->id;
            if (!p->owner) { e.Fail("missing owner"); return; }
            e.Words(p->id, p->owner->id, p->scan_countdown, p->relative_angle, p->angle, p->rotation_time);
            for (const auto& ammo : p->ammo) e.Words(ammo.remaining, ammo.field_04);
            PartMode(e, p->active);
            PartMode(e, p->pending);
        }
    });
    domain(4, "building", [](Encoder& e) {
        auto& buildings = scratch.buildings;
        buildings.clear();
        if (!AppendChain(building_head(), buildings)) { e.Fail("cyclic building list"); return; }
        if (!SortIDs(e, buildings)) return;
        e.Words(buildings.size());
        for (const auto* b : buildings) {
            e.id = b->id;
            Building(e, *b);
        }
    });
    domain(5, "projectile", [](Encoder& e) {
        auto& projectiles = scratch.projectiles;
        projectiles.clear();
        if (!AppendChain(projectile_head(), projectiles)) { e.Fail("cyclic projectile list"); return; }
        CollectWaves(scratch.waves);
        CollectVortices(scratch.vortices);
        if (!SortEffects(e, scratch.waves) || !SortEffects(e, scratch.vortices)) return;
        for (const auto& wave : scratch.waves) projectiles.push_back(wave.projectile);
        for (const auto& vortex : scratch.vortices) projectiles.push_back(vortex.projectile);
        if (!SortIDs(e, projectiles, true)) return;
        e.Words(projectiles.size());
        for (const auto* p : projectiles) {
            e.id = p->id;
            Projectile(e, *p);
        }
    });
    domain(6, "AI team", [](Encoder& e) {
        e.Words(std::size(teams()));
        for (int i = 0; i < static_cast<int>(std::size(teams())); ++i) {
            e.id = i;
            const auto* a = strategy_map() ? strategy_map()->teams[i] : nullptr;
            e.Words(i);
            e.writer.U8(a && AI_IsEnabled(i));
            e.writer.U8(a != nullptr);
            if (!a) continue;
            e.Words(a->index, a->constructor_argument, a->spending);
            e.Words(a->balances);
            e.Words(a->budget_weights);
            e.Float(a->budget_total, "budget_total");
            e.Words(a->reserve_caps);
            e.Words(a->credit_distribution, a->base_x, a->base_y, a->next_squad_id, a->goal_index,
                    a->match_index, a->assigned_strength, a->requested_transports, a->construction_countdown);
            const auto& queue = a->build_queue;
            if (queue.count < 0 || queue.count > static_cast<int>(std::size(queue.nodes))) {
                e.Fail("invalid build queue count");
                return;
            }
            e.Words(queue.cursor, queue.count, queue.requested);
            for (int j = 0; j < queue.count; ++j) {
                const auto& item = queue.nodes[j];
                e.Words(item.count, item.id, item.account, item.kind, item.priority_index);
            }
        }
    });
    domain(7, "effect", [](Encoder& e) {
        e.Words(scratch.waves.size());
        for (const auto& wave : scratch.waves) {
            e.Words(wave.projectile->id, wave.speed, wave.x, wave.y, wave.remaining, wave.dx, wave.dy);
            e.writer.U16(static_cast<std::uint16_t>(wave.spacing));
            e.writer.U8(wave.active_nodes);
            e.writer.U8(wave.node_count);
            for (unsigned i = 0; i < wave.node_count; ++i) {
                const auto& node = wave.nodes[i];
                e.writer.U16(static_cast<std::uint16_t>(node.lane));
                e.Words(node.x, node.y);
            }
        }
        e.Words(scratch.vortices.size());
        for (const auto& vortex : scratch.vortices) {
            e.kind = "vortex";
            e.id = vortex.projectile->id;
            e.Words(e.id, vortex.x, vortex.y, vortex.remaining);
            e.Float(vortex.maximum_scale, "maximum_scale");
            e.Float(vortex.scale, "scale");
        }
    });
    if (!error.empty()) return false;

    Writer combined;
    constexpr char magic[] = "DRWS";
    combined.Bytes(std::as_bytes(std::span(magic).first<4>()));
    combined.U32(1);
    for (auto hash : captured.domains) combined.U64(hash);
    captured.world = combined.Value();
    out = captured;
    return true;
}

namespace {

struct Window {
    Summary summary{};
    Writer digest;
    std::size_t first = 0, count = 0;
    unsigned acts = 0;
    Stage last{};
    bool sealed = false;
};

struct Observer {
    std::array<Sample, 1024> samples{};
    std::array<Window, 3> windows{};
    std::size_t current = 0, next = 0;
    Writer commands;
    std::string error;
    void (*sink)(const Sample&) = nullptr;
    void (*timing_sink)(std::uint64_t) = nullptr;
    bool active = false;
    bool initial = false;
    bool diagnostic = false;
    Summary last_sealed{};
};

Observer observer;

void Open(std::uint32_t round) {
    auto& w = observer.windows[observer.current];
    w = {};
    w.first = observer.next;
    w.summary = {round, timer_cycles(), 0};
    constexpr char magic[] = "DRRW";
    w.digest.Bytes(std::as_bytes(std::span(magic).first<4>()));
    w.digest.U32(1);
    w.digest.U32(round);
}

template<class T>
T Field(const ORDER& order, unsigned offset) {
    T value;
    std::memcpy(&value, order.payload + offset, sizeof value);
    return value;
}

// For each producer layout: carrier length and one digit per initialized
// field (its width), or '.' for a byte the producer never writes.
struct Layout { unsigned length; std::string_view fields; };

Layout OrderLayout(unsigned type) {
    switch (type) {
    case 0x03: case 0x04: return {6, "1.22"};
    case 0x05: return {6, "221."};
    case 0x06: case 0x07: return {8, "41..."};
    case 0x08: return {8, "1.222"};
    case 0x0B: return {8, "11222"};
    case 0x0D: case 0x18: case 0x1D: return {2, "11"};
    case 0x0A: case 0x0C: case 0x15: case 0x1A: case 0x1B: case 0x1C:
    case 0x1E: case 0x3E: return {1, "1"};
    case 0x0E: return {12, "1...422"};
    case 0x0F: case 0x10: case 0x11: case 0x16: return {8, "1...4"};
    case 0x14: case 0x27: case 0x28: case 0x29: case 0x3B: case 0x47: return {8, "422"};
    case 0x12: case 0x13: case 0x17: case 0x19: case 0x1F: case 0x20: case 0x22:
    case 0x23: case 0x24: case 0x25: case 0x26: case 0x2B: case 0x2F: case 0x32:
    case 0x34: case 0x37: case 0x38: case 0x3D: case 0x44: case 0x45: case 0x46: return {4, "4"};
    case 0x33: return {12, "4422"};
    case 0x41: return {12, "444"};
    case 0x43: return {8, "44"};
    default: return {0, ""};
    }
}

} // namespace

void Begin(std::uint32_t first_round, bool diagnostic)
{
    observer.windows = {};
    observer.current = observer.next = 0;
    observer.commands = {};
    observer.error.clear();
    observer.active = true;
    observer.diagnostic = diagnostic;
    observer.last_sealed = {};
    observer.initial = true;
    Open(first_round);
    Observe(Stage::initial);
    observer.initial = false;
}

bool Active() noexcept { return observer.active; }
bool Diagnostic() noexcept { return observer.diagnostic; }
Summary LastSealed() noexcept { return observer.last_sealed; }
bool Healthy() noexcept { return observer.error.empty(); }
const std::string& LastError() noexcept { return observer.error; }

void SetSink(void (*sink)(const Sample&)) { observer.sink = sink; }
void SetTimingSink(void (*sink)(std::uint64_t)) { observer.timing_sink = sink; }

void End() noexcept
{
    observer.active = false;
    observer.diagnostic = false;
    observer.sink = nullptr;
    observer.timing_sink = nullptr;
}

void Observe(Stage stage)
{
    if (!Active() || !Healthy()) return;
    auto& w = observer.windows[observer.current];
    const auto cycle = static_cast<std::uint32_t>(timer_cycles());
    const bool valid =
        (stage == Stage::initial && observer.initial) ||
        (stage == Stage::act && (!w.count || w.last == Stage::act) &&
         cycle == w.summary.cycle + 1u && ++w.acts <= 180) ||
        (stage == Stage::dispatch && (!w.count || w.last == Stage::act) && cycle == w.summary.cycle);
    if (!valid) { observer.error = "invalid simulation window timing"; return; }
    if (std::ranges::any_of(observer.windows, [](const Window& window) {
            return window.count != 0 && window.first == observer.next;
        })) {
        observer.error = "simulation window ring exhausted";
        return;
    }
    Sample sample{stage, w.summary.round, cycle, {},
                   stage == Stage::dispatch ? observer.commands.Value() : Writer{}.Value()};
    using Clock = std::chrono::steady_clock;
    const auto started = observer.timing_sink ? Clock::now() : Clock::time_point{};
    if (!Capture(sample.snapshot, observer.error)) return;
    w.digest.U8(static_cast<std::uint8_t>(stage));
    w.digest.U32(cycle);
    w.digest.U64(sample.snapshot.world);
    w.digest.U64(sample.commands);
    w.summary.cycle = cycle;
    w.last = stage;
    ++w.count;
    observer.samples[observer.next] = sample;
    observer.next = (observer.next + 1) % observer.samples.size();
    observer.commands = {};
    if (observer.timing_sink)
        observer.timing_sink(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started).count()));
    if (observer.sink) observer.sink(sample);
}

void RecordOrder(const ORDER& order)
{
    if (!Active() || !Healthy()) return;
    if (order.type >= 72 || order.flags >= 9) { observer.error = "invalid command header"; return; }
    auto& digest = observer.commands;
    digest.U8(order.type);
    digest.U8(order.flags);
    if (order.type == 1) {
        const auto& units = order.selected_units;
        if (units.count < 0 || static_cast<unsigned>(units.count) > (UINT32_MAX - 4u) / 4u) {
            observer.error = "invalid command selection count";
            return;
        }
        digest.U32(4u + 4u * static_cast<unsigned>(units.count));
        digest.U32(static_cast<std::uint32_t>(units.count));
        auto* node = units.head;
        for (int i = 0; i < units.count; ++i) {
            if (!node) { observer.error = "short command selection"; return; }
            digest.U32(static_cast<std::uint32_t>(node->handle.id));
            node = node->next;
        }
        if (node) observer.error = "long command selection";
        return;
    }
    const auto layout = OrderLayout(order.type);
    if (order.command != layout.length) { observer.error = "invalid command length"; return; }
    auto bytes = layout.length;
    for (const char c : layout.fields) if (c == '.') --bytes;
    digest.U32(bytes);
    unsigned offset = 0;
    for (const char c : layout.fields) {
        switch (c) {
        case '.': ++offset; break;
        case '1': digest.U8(Field<std::uint8_t>(order, offset)); ++offset; break;
        case '2': digest.U16(Field<std::uint16_t>(order, offset)); offset += 2; break;
        case '4': digest.U32(Field<std::uint32_t>(order, offset)); offset += 4; break;
        }
    }
}

Summary Seal()
{
    if (!Active() || !Healthy()) return {};
    auto& w = observer.windows[observer.current];
    if (!w.count || w.summary.cycle != timer_cycles()) {
        observer.error = "cannot seal an empty or stale simulation window";
        return {};
    }
    w.summary.hash = w.digest.Value();
    w.sealed = true;
    const auto summary = w.summary;
    observer.last_sealed = summary;
    observer.current = (observer.current + 1) % observer.windows.size();
    observer.commands = {};
    Open(summary.round + 1u);
    return summary;
}

bool SealRound(std::uint32_t round, Summary& summary)
{
    if (!Active() || !Healthy()) return false;
    if (observer.windows[observer.current].summary.round != round) {
        observer.error = "unexpected outbound simulation round";
        return false;
    }
    summary = Seal();
    return Healthy();
}

bool Compare(Summary local, Summary remote, int slot, int team)
{
    if (local.round == remote.round && local.cycle == remote.cycle && local.hash == remote.hash)
        return true;
    Orders_ReportWorldMismatch(slot, team, local.round, local.cycle, remote.cycle, local.hash, remote.hash);
    return false;
}

bool DumpMismatch(int slot, int team, Summary local, Summary remote,
                  std::uint32_t legacy_crc, bool legacy_only)
{
    std::ofstream out("mp-sync.jsonl", std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "{\"kind\":\"mismatch\",\"schema\":1,\"slot\":" << slot << ",\"team\":" << team
        << ",\"round\":" << local.round << ",\"local_cycle\":" << local.cycle
        << ",\"remote_cycle\":";
    if (legacy_only) out << "null";
    else out << remote.cycle;
    out << ",\"local_hash\":\"" << std::hex << std::setfill('0') << std::setw(16) << local.hash
        << "\",\"remote_hash\":";
    if (legacy_only) out << "null";
    else out << '"' << std::setw(16) << remote.hash << '"';
    out << ",\"legacy_crc\":\"" << std::setw(8) << legacy_crc << "\"}\n" << std::dec;
    std::size_t count = 0;
    for (std::size_t distance = observer.windows.size(); distance != 0; --distance) {
        const auto& window = observer.windows[(observer.current + distance) % observer.windows.size()];
        // The current window and any acts after the failing send are not
        // evidence for that sealed comparison.
        if (!window.sealed || local.round - window.summary.round > 1u) continue;
        for (std::size_t i = 0; i < window.count; ++i) {
            const auto& s = observer.samples[(window.first + i) % observer.samples.size()];
            const char* stage = s.stage == Stage::initial ? "initial" : s.stage == Stage::act ? "act" : "dispatch";
            out << "{\"kind\":\"sample\",\"round\":" << s.round << ",\"cycle\":" << s.cycle
                << ",\"stage\":\"" << stage << "\",\"world\":\"" << std::hex << std::setw(16)
                << s.snapshot.world << "\",\"commands\":\"" << std::setw(16) << s.commands
                << "\",\"domains\":[";
            for (std::size_t j = 0; j < s.snapshot.domains.size(); ++j) {
                if (j) out << ',';
                out << '"' << std::setw(16) << s.snapshot.domains[j] << '"';
            }
            out << "]}\n" << std::dec;
            ++count;
        }
    }
    out << "{\"kind\":\"end\",\"samples\":" << count << "}\n";
    out.close();
    return out.good();
}

} // namespace dk::world_sync
