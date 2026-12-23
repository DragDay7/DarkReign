#include "menus/mm_instant_rules.h"
#include "menus/mm_instant_chat_state.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"

#include "core/debug.h"
#include "platform/dk_platform.h"
#include "menus/mm_instant_match.h"
#include "net/net_session.h"
#include "net/net_slot.h"
#include "core/tlog.h"

#include <cstdlib>

namespace dk::mm_instant_rules {
namespace {

constexpr int kSlotCount = 8;
constexpr const char* kNetSource = original_data::str_0060FC48;
constexpr const char* kSlotSource = original_data::str_006109F8;
constexpr const char* kSessionSource = original_data::str_00610B6C;
constexpr const char* kHostExpression = original_data::str_00610A9C;

NET_SLOT_INFO& local_slot() noexcept { return net_local_slot; }
inline std::uint16_t& local_player_id() noexcept { return ::dk::g_local_player_id; }
inline auto& slot_update_lockout() noexcept { return ::dk::g_slot_update_lockout; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }
inline int& instant_action() noexcept { return ::dk::g_instant_action; }
inline auto& map_type() noexcept { return reinterpret_cast<int&>(::dk::g_lobby_map_type); }
inline auto& chat_slots() noexcept { return ::dk::mm_instant::lobby_chat_controls; }

NET_SLOT_INFO& slot_at(int index) {
    return net_slots[index];
}


void assert_host(int line, const char* file, const char* expression = kHostExpression) {
    if (!mm_instant::IsLocalHost()) Debug_Assert(line, file, expression);
}

template<class... Args>
void trace(const char* file, int line, std::uint32_t mask, const char* format, Args... args) {
    log_file() = file;
    log_line() = line;
    tlog(mask, format, args...);
}

void write_field(std::uint8_t& byte, unsigned mask, unsigned value) {
    byte = static_cast<std::uint8_t>((byte & ~mask) | (value & mask));
}

void clear_ready() {
    for (int i = 0; i < kSlotCount; ++i) mm_instant::SetSlotReady(i, 0);
}

// 0058EF20 -> 0058F310. The original serializes 28 rule bytes and eight
// slots behind the two-byte opcode. The scratch packet is never read on
// this path: the broadcaster skips nonhumans, the sentinel ID and self.
void publish_session() {
    trace(kNetSource, 0x6B9, 0x8000, original_data::str_006106B8, 158);
    for (int i = 0; i < kSlotCount; ++i) {
        if (!mm_instant::HumanSlot(i)) continue;
        const auto id = slot_at(i).id;
        if (id != 0xFA01U && id != local_player_id()) {
            // Unresolved transport edge: 0058F310 would call 0058F170.
            std::abort();
        }
    }
}

int signed_field(unsigned value, unsigned sign_bit) {
    return static_cast<int>(value ^ sign_bit) - static_cast<int>(sign_bit);
}

// Host half of 00592270, reached by 00590340. The metadata notices for
// changing the ID/type do not update those fields.
void apply_local_slot() {
    assert_host(0x61D, kSessionSource);
    if (slot_update_lockout()) {
        trace(kSessionSource, 0x622, 2, original_data::str_00611248);
        return;
    }

    const auto id = local_slot().id;
    int index = 0;
    while (index < kSlotCount && slot_at(index).id != id) ++index;
    if (index == kSlotCount) {
        trace(kSessionSource, 0x62C, 1, original_data::str_00611220, static_cast<int>(id));
        return;
    }

    auto& slot = slot_at(index);
    const auto& local = local_slot();
    if (slot.id != local.id) {
        // The original log looks up the second ID using the slot accessor.
        trace(kSessionSource, 0x63B, 1, original_data::str_006111F0, index,
              static_cast<int>(slot_at(local.id).id), static_cast<int>(local.id));
    }
    if ((slot.flags & 7) != (local.flags & 7)) {
        trace(kSessionSource, 0x642, 1, original_data::str_006111BC, index, slot.flags & 7, local.flags & 7);
    }
    if ((slot.flags ^ local.flags) & 8) {
        trace(kSessionSource, 0x648, 0x8000, original_data::str_0061119C, index, (local.flags >> 3) & 1);
        mm_instant::SetSlotReady(index, (local.flags >> 3) & 1);
    }

    bool reset_ready = false;
    const auto sync = [&](std::uint8_t& target, const std::uint8_t& source, unsigned mask,
                          int assert_line, int line, const char* format, int reported) {
        if (!((target ^ source) & mask)) return;
        trace(kSessionSource, line, 0x8000, format, index, reported);
        assert_host(assert_line, kSlotSource);
        write_field(target, mask, source);
        reset_ready = true;
    };
    sync(slot.flags, local.flags, 0x30, 0x16C, 0x651, original_data::str_00611180, (local.flags >> 4) & 3);
    sync(slot.flags, local.flags, 0x40, 0x177, 0x65B, original_data::str_00611164, (local.flags >> 6) & 1);
    sync(slot.side_start_bits, local.side_start_bits, 0x0F, 0x182, 0x665, original_data::str_0061114C,
         signed_field(local.side_start_bits & 0xF, 8));
    // The start-change trace reuses the ready format and reports its bit.
    sync(slot.side_start_bits, local.side_start_bits, 0xF0, 0x18D, 0x66F, original_data::str_0061119C,
         (local.flags >> 3) & 1);
    sync(slot.team_bits, local.team_bits, 0x1F, 0x198, 0x679, original_data::str_00611134,
         signed_field(local.team_bits & 0x1F, 16));
    sync(slot.color_bits, local.color_bits, 0x0F, 0x1A3, 0x683, original_data::str_0061111C, local.color_bits & 0xF);
    sync(slot.handicap_bits, local.handicap_bits, 0x3F, 0x1AE, 0x68D, original_data::str_00611100,
         local.handicap_bits & 0x3F);
    for (int i = 0; i < kSlotCount; ++i) {
        if (slot.relations[i] == local.relations[i]) continue;
        trace(kSessionSource, 0x699, 0x8000, original_data::str_006110D8, index, i,
              static_cast<int>(local.relations[i]));
        assert_host(0x1B9, kSlotSource);
        slot.relations[i] = local.relations[i];
        reset_ready = true;
    }
    if (reset_ready) clear_ready();
    publish_session();
}

} // namespace

void AnnounceRules() {
    if (!instant_action()) {
        ::dk::NET_SESSION_send_update();
        return;
    }
    assert_host(0x474, kSessionSource, original_data::str_00611050);
    clear_ready();
    publish_session();
}

void PublishLocalSlot() {
    if (!instant_action()) {
        ::dk::NET_SLOT_send_update();
        return;
    }
    apply_local_slot();
}

int UpdateChatSlotType(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x16 || !mm_instant::IsLocalHost()) return 0;
    bool changed = false;
    for (int slot = 0; slot < kSlotCount; ++slot) {
        const int new_type = chat_slots()[slot]->requested_type;
        // Human rows are managed through the network join/kick paths.
        if (slot == mm_instant::LocalSlot() || mm_instant::HumanSlot(slot)) continue;
        if (mm_instant::SlotType(slot) == new_type) continue;
        if (!new_type || (new_type >= 2 && new_type <= 4)) {
            SetSlotSide(slot, -1);
            SetSlotStart(slot, -1);
            SetSlotColour(slot, 8);
            SetSlotHandicap(slot, 0);
            if (new_type && instant_action() && map_type() != 1) {
                SetSlotTeam(slot, slot + 1);
            } else {
                SetSlotTeam(slot, 0);
                for (int other = 0; other < kSlotCount; ++other) SetSlotRelation(slot, other, new_type ? 1 : 2);
            }
            SetSlotType(slot, new_type);
            changed = true;
        }
    }
    if (changed) AnnounceRules();
    return 0;
}

void SetSlotType(int slot, int type) {
    assert_host(0x156, kSlotSource);
    write_field(slot_at(slot).flags, 7, static_cast<unsigned>(type));
}

void SetSlotRelation(int slot, int other, int relation) {
    assert_host(0x1B9, kSlotSource);
    slot_at(slot).relations[other] = static_cast<std::uint8_t>(relation);
    if (slot == mm_instant::LocalSlot()) SetLocalRelation(other, relation);
}

void SetSlotSide(int slot, int side) {
    assert_host(0x182, kSlotSource);
    write_field(slot_at(slot).side_start_bits, 0x0F, static_cast<unsigned>(side));
    if (slot == mm_instant::LocalSlot()) SetLocalSide(side);
}

void SetSlotStart(int slot, int start) {
    assert_host(0x18D, kSlotSource);
    write_field(slot_at(slot).side_start_bits, 0xF0, static_cast<unsigned>(start) << 4);
    if (slot == mm_instant::LocalSlot()) SetLocalStart(start);
}

void SetSlotTeam(int slot, int team) {
    assert_host(0x198, kSlotSource);
    write_field(slot_at(slot).team_bits, 0x1F, static_cast<unsigned>(team));
    if (slot == mm_instant::LocalSlot()) SetLocalTeam(team);
}

void SetSlotColour(int slot, int colour) {
    assert_host(0x1A3, kSlotSource);
    write_field(slot_at(slot).color_bits, 0x0F, static_cast<unsigned>(colour));
    if (slot == mm_instant::LocalSlot()) SetLocalColour(colour);
}

void SetSlotHandicap(int slot, int handicap) {
    assert_host(0x1AE, kSlotSource);
    write_field(slot_at(slot).handicap_bits, 0x3F, static_cast<unsigned>(handicap));
    if (slot == mm_instant::LocalSlot()) SetLocalHandicap(handicap);
}

void SetLocalSide(int side) {
    write_field(local_slot().side_start_bits, 0x0F, static_cast<unsigned>(side));
}

void SetLocalStart(int start) {
    write_field(local_slot().side_start_bits, 0xF0, static_cast<unsigned>(start) << 4);
}

void SetLocalTeam(int team) {
    write_field(local_slot().team_bits, 0x1F, static_cast<unsigned>(team));
}

void SetLocalColour(int colour) {
    write_field(local_slot().color_bits, 0x0F, static_cast<unsigned>(colour));
}

void SetLocalHandicap(int handicap) {
    write_field(local_slot().handicap_bits, 0x3F, static_cast<unsigned>(handicap));
}

void SetLocalRelation(int other, int relation) {
    local_slot().relations[other] = static_cast<std::uint8_t>(relation);
}

} // namespace dk::mm_instant_rules
