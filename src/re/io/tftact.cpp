#include "io/tftact.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#endif
#include "core/error.h"
#ifdef DARKREIGN_PORTMASTER
#include "platform/handheld_options.h"
#endif
#include "net/net.h"
#include "sim/orders.h"
#include "core/tactics.h"
#include "render/enhanced_visuals.h"
#include "render/video.h"
#include "render/video_display.h"
#include "core/tlog.h"

#include "core/str.h"
#include "core/utils.h"

#include <bit>
#include <charconv>
#include <cstring>
#include <initializer_list>
#include <iterator>

namespace dk {
namespace {

using AddressEntry = TACTICS_ADDRESS_NODE;
using LogMode = original_data::LogCategory;




char configuration_filename[0x100]{};

#ifdef DARKREIGN_PORTMASTER
constexpr char handheld_section[] = "Handheld";
constexpr const char* handheld_keys[]{"SwapShouldersAndTriggers", "SwapFaceButtons", "Fixed640x480"};
bool handheld_options[std::size(handheld_keys)]{};
#endif

const char* ini_filename() {
    return configuration_filename;
}

std::int32_t clamp_int(std::int32_t value, std::int32_t minimum, std::int32_t maximum) {
    if (value < minimum) {
        return minimum;
    }
    return value > maximum ? maximum : value;
}

std::int32_t profile_int(const char* section, const char* key, std::int32_t fallback) {
    return std::bit_cast<std::int32_t>(
        ::GetPrivateProfileIntA(section, key, fallback, ini_filename()));
}

void profile_string(const char* section, const char* key, const char* fallback,
                    char* output, std::uint32_t capacity) {
    if (!::GetPrivateProfileStringA(
            section, key, original_data::str_005D65CC, output, capacity, ini_filename())) {
        ::dk::strmcpy(output, fallback, capacity);
    }
}

void read_string(const char* section, const char* key, const char* fallback,
                 char* output, std::uint32_t capacity) {
    profile_string(section, key, fallback, output, capacity);
}

std::int32_t read_int(const char* section, const char* key, std::int32_t fallback,
                      std::int32_t minimum, std::int32_t maximum) {
    return clamp_int(profile_int(section, key, fallback), minimum, maximum);
}

std::int32_t cfg_int(const char* section, const char* key, std::int32_t fallback,
                     std::int32_t minimum, std::int32_t maximum) {
    return CFG_GetInt(section, key, fallback, minimum, maximum);
}

std::int32_t write_string(const char* section, const char* key, const char* value) {
    const auto* key_text = key;
    return ::WritePrivateProfileStringA(section, key_text, value, ini_filename());
}

std::int32_t write_int(const char* section, const char* key, std::int32_t value, char* text) {
    ::_itoa(value, text, 10);
    return write_string(section, key, text);
}

constexpr char campaign_section[] = "Campaign";
constexpr char mission_unlocked_key[] = "BaseMissionUnlocked";
constexpr const char* completion_keys[]{
    "BaseFreedomGuardWins", "ExpansionFreedomGuardCompleted",
    "BaseImperiumWins", "ExpansionImperiumCompleted",
};

int read_campaign_int(const char* key, int minimum, int maximum) {
    if (!*ini_filename()) return minimum;
    char text[32]{};
    const auto length = ::GetPrivateProfileStringA(campaign_section, key, "", text,
                                                   sizeof(text), ini_filename());
    int value{};
    const auto end = text + length;
    const auto result = std::from_chars(text, end, value);
    if (length == sizeof(text) - 1 || result.ec != std::errc{} || result.ptr != end ||
        value < minimum || value > maximum) return minimum;
    return value;
}

void report(const char* file, std::uint32_t line, std::uint32_t severity,
            const char* format, const char* value) {
    ::dk::g_error_file = file;
    reinterpret_cast<std::uint32_t&>(::dk::g_error_line) = line;
    ::dk::_error(severity, format, value);
}

bool equal(const char* left, const char* right) {
    while (*left == *right) {
        if (*left == '\0') {
            return true;
        }
        ++left;
        ++right;
    }
    return false;
}

bool port_id(std::int32_t category, const char* name, std::uint32_t& id) {
    ::dk::NET_enumerate_ports(category);
    for (std::int32_t i = 0; ::dk::NET_port_exists(i); ++i) {
        if (equal(::dk::NET_port_name(i), name)) {
            id = ::dk::NET_port_id(i);
            return true;
        }
    }
    return false;
}

void read_book(AddressEntry** head, const char* list_section, const char* list_default,
               const char* entry_section, const char* entry_default) {
    char keys[0x2000];
    char value[0x200];
    const auto read = &::GetPrivateProfileStringA;
    if (!read(list_section, nullptr, list_default, keys, sizeof(keys), ini_filename()) || !*keys) {
        return;
    }
    for (const char* key = keys; *key; key = std::strchr(key, 0) + 1) {
        if (read(entry_section, key, entry_default, value, sizeof(value), ini_filename())) {
            if (auto* separator = std::strchr(value, ';')) {
                *separator = '\0';
                ::dk::Tactics_AddAddressBookEntry(
                    reinterpret_cast<dk::TACTICS_ADDRESS_NODE**>(head), value, separator + 1);
            }
        }
    }
}

void write_book(const AddressEntry* entry, const char* clear_section, const char* clear_value,
                const char* value_format, const char* key_format, const char* key_prefix,
                const char* entry_section) {
    char value[0x200];
    char key[0x40];
    write_string(clear_section, 0, clear_value);
    if (!entry) {
        return;
    }
    const auto print = &std::sprintf;
    std::int32_t index = 0;
    do {
        print(value, value_format, entry->name, entry->address);
        print(key, key_format, key_prefix, index++);
        ::WritePrivateProfileStringA(entry_section, key, value, ini_filename());
        entry = entry->next;
    } while (entry);
}

} // namespace

#ifdef DARKREIGN_PORTMASTER
bool HandheldOptionEnabled(HandheldOption option) noexcept {
    return handheld_options[static_cast<unsigned>(option)];
}

bool SetHandheldOption(HandheldOption option, bool enabled) {
    const auto index = static_cast<unsigned>(option);
    if (!write_string(handheld_section, handheld_keys[index], enabled ? "1" : "0")) return false;
    handheld_options[index] = enabled;
    return true;
}
#endif

CampaignProgress Textfile_LoadCampaignProgress() {
    CampaignProgress progress;
    progress.mission_unlocked = read_campaign_int(mission_unlocked_key, CampaignProgress::first_mission,
                                                 CampaignProgress::base_final_mission);
    for (unsigned i = 0; i < progress.completion.size(); ++i) {
        const auto limit = i % 2 ? CampaignProgress::expansion_mission_count : CampaignProgress::base_win_mask;
        progress.completion[i] = static_cast<std::uint16_t>(read_campaign_int(completion_keys[i], 0, limit));
    }
    return progress;
}

bool Textfile_SaveCampaignProgress(const CampaignProgress& progress) {
    if (!*ini_filename()) return false;
    const auto saved = Textfile_LoadCampaignProgress();
    char text[16]{};
    bool ok = true;
    if (progress.mission_unlocked != saved.mission_unlocked)
        ok = write_int(campaign_section, mission_unlocked_key, progress.mission_unlocked, text) != 0;
    for (unsigned i = 0; i < progress.completion.size(); ++i) {
        if (progress.completion[i] != saved.completion[i] &&
            !write_int(campaign_section, completion_keys[i], progress.completion[i], text)) ok = false;
    }
    return ok;
}

std::int32_t Textfile_ParseINI(const char* filename) {
    if (::_access(filename, 4)) {
        report(original_data::str_005D65DC, 370, 0, original_data::str_005D6600, filename);
    }

    ::dk::strmcpy(configuration_filename, filename, sizeof(configuration_filename));
#ifdef DARKREIGN_PORTMASTER
    for (unsigned i = 0; i < std::size(handheld_keys); ++i)
        handheld_options[i] = profile_int(handheld_section, handheld_keys[i], 0) == 1;
#endif
    Tactics_InitialiseTINFO();
    CFG_ParseEngineSetup();

    const auto clear_log = cfg_int(original_data::str_005D6B1C, original_data::str_005D6B10, 1, 0, 1);
    auto& log_mask = ::dk::logging_options.mask;
    log_mask = 0;
    ::dk::logging_options.clear = static_cast<std::uint8_t>(clear_log);
    for (const auto& mode : original_data::log_categories) {
        if (CFG_GetInt(original_data::str_005D6B24, mode.key, 0, 0, 1)) {
            log_mask |= mode.mask;
        }
    }
    ::dk::logging_options.to_file = static_cast<std::uint8_t>(cfg_int(original_data::str_005D6B38, original_data::str_005D6B2C, 0, 0, 1));
    ::dk::logging_options.reserved_a = static_cast<std::uint8_t>(cfg_int(original_data::str_005D6B4C, original_data::str_005D6B40, 0, 0, 1));
    ::dk::logging_options.reserved_b = static_cast<std::uint8_t>(cfg_int(original_data::str_005D6B64, original_data::str_005D6B54, 0, 0, 1));
    auto& log_to_mono = ::dk::logging_options.to_mono;
    log_to_mono = static_cast<std::uint8_t>(cfg_int(original_data::str_005D6B78, original_data::str_005D6B6C, 0, 0, 1));
    if (log_to_mono) {
        log_mask |= 0x2000;
    }
    CFG_GetString(original_data::str_005D69DC, original_data::str_005D69D4, original_data::str_005D69D0, ::dk::logging_options.path, 0x104);
    reinterpret_cast<std::int32_t&>(::dk::logging_options.mono_columns) = cfg_int(original_data::str_005D69F4, original_data::str_005D69EC, 79, 0, 79);
    reinterpret_cast<std::int32_t&>(::dk::logging_options.mono_rows) = cfg_int(original_data::str_005D6A14, original_data::str_005D6A04, 3, 0, 24);
    CFG_ParseLoggingVerbosity();
    CFG_ParseLoggingVerbosity();
    if (!log_mask) {
        log_mask = 3;
    }

    auto& fire = reinterpret_cast<std::int8_t&>(::dk::tactics_settings.allow_fire);
    fire = static_cast<std::int8_t>(read_int(original_data::str_005D6B8C, original_data::str_005D6B80, fire, 0, 1));
    auto& move = reinterpret_cast<std::int8_t&>(::dk::tactics_settings.allow_move);
    move = static_cast<std::int8_t>(read_int(original_data::str_005D6BA8, original_data::str_005D6B9C, move, 0, 1));
    auto& delay = reinterpret_cast<std::int32_t&>(::dk::tactics_settings.tooltip_delay);
    delay = cfg_int(original_data::str_005D6BC4, original_data::str_005D6BB8, delay, 0, 1000);
    ::dk::Tactics_SetGameSpeed(cfg_int(original_data::str_005D6BE0, original_data::str_005D6BD4, default_game_speed, 0, 60));
    ::dk::tactics_run_options.brightness = static_cast<std::int8_t>(cfg_int(original_data::str_005D6BFC, original_data::str_005D6BF0, 5, 1, 9));
    SetEnhancedVisuals(read_int("Display", "EnhancedVisuals", 0, 0, 1) != 0);
    ::dk::tactics_settings.scroll_speed = static_cast<std::uint16_t>(cfg_int(original_data::str_005D6C18, original_data::str_005D6C0C, 20, 0, 50));
    mouse_edge_scroll = read_int("Gameplay", "EdgeScroll", 1, 0, 1) != 0;
    continue_in_background = read_int("Gameplay", "RunInBackground", 0, 0, 1) != 0;
    Video_SetMouseCapture(read_int("Gameplay", "MouseCapture", 1, 0, 1) != 0);
    tactics_settings.digital_volume = cfg_int(original_data::str_005D6C38, original_data::str_005D6C28, default_digital_volume, 0, 127);
    music_volume = read_int("Audio", "MusicVolume", default_music_volume, 0, 127);
    ::dk::tactics_settings.scroll_inverted = static_cast<std::uint8_t>(cfg_int(original_data::str_005D6C58, original_data::str_005D6C48, 0, 0, 1));
    ::dk::tactics_settings.advanced_panel = static_cast<std::uint8_t>(cfg_int(original_data::str_005D6C78, original_data::str_005D6C68, 0, 0, 1));
    auto* player = network_identity.player_name;
    auto* server = network_identity.server_name;
    *player = '\0';
    *server = '\0';
    read_string(original_data::str_005D6D60, original_data::str_005D6D54, original_data::str_005D6D50, player, 0x10);
    read_string(original_data::str_005D6D80, original_data::str_005D6D70, original_data::str_005D6D6C, server, 0x40);
    auto& scan = network_identity.scan_servers;
    scan = cfg_int(original_data::str_005D6D9C, original_data::str_005D6D8C, scan, 0, 1);
    CFG_ParseMultiSerial();
    CFG_ParseMultiModem();
    if (!*player) {
        report(original_data::str_005D6DA8, 799, 4, original_data::str_005D6DCC, ini_filename());
    }
    return 1;
}

std::int32_t CFG_GetString(const char* section, const char* key, const char* fallback,
                                      char* output, std::uint32_t capacity) {
    profile_string(section, key, fallback, output, capacity);
    return 1;
}

std::int32_t CFG_GetInt(const char* section, const char* key, std::int32_t fallback,
                                   std::int32_t minimum, std::int32_t maximum) {
    return clamp_int(profile_int(section, key, fallback), minimum, maximum);
}

void Tactics_InitialiseTINFO() {
    g_viewing_team = 0;
    tactics_save_state.reserved = 0;
    g_expansion_capability = g_expansion_authorized = g_original_authorized = 0;
    g_check_game_cd = g_active_expansion_rules = g_video_state = 0;
    ::dk::g_editing_flags = 0;
    ::dk::tactics_run_options.skip_shell = 0;
    ::dk::tactics_run_options.check_end_conditions = 1;
    ::dk::primary_production_queue = 1;
    for (auto* flag : {&tactics_run_options.base_initialized, &tactics_run_options.common_initialized,
                        &tactics_run_options.game_initialized, &tactics_run_options.window_mode,
                        &tactics_run_options.orders_log_enabled, &tactics_run_options.state_messages,
                        &tactics_run_options.close_statistics, &tactics_run_options.benchmark_enabled,
                        &tactics_run_options.bypass_exception_handler, &tactics_run_options.paused}) {
        *flag = 0;
    }
    debug_allocation_mode = 0;
    for (auto& flag : game_rule_flags) flag = 0;
    ::dk::tactics_settings.allow_move = 1;
    ::dk::tactics_settings.allow_fire = 1;
    tactics_run_options.editor_active = 0;
    tactics_settings.scroll_inverted = 0;
    tactics_settings.advanced_panel = 0;
    g_network_start_mode = 0;
    g_resume_network_session = 0;
    network_identity.player_name[0] = '\0';
    network_identity.server_name[0] = '\0';
    network_identity.scan_servers = 1;
    internet_address_book = nullptr;
    modem_phone_book = nullptr;
    ::dk::transport_options.serial_port = 1;
    ::dk::transport_options.modem_port = 1;
    transport_options.phone[0] = '\0';
    transport_options.initialization[0] = '\0';
    ::dk::transport_options.dialing = 0;
    ::dk::tactics_settings.reserved_switch = 0;
    ::dk::tactics_run_options.reserved_switch = 0;
    reinterpret_cast<std::uint32_t&>(::dk::g_instant_action) = 0;
    reinterpret_cast<std::uint32_t&>(::dk::g_game_tech_level) = 100;
    reinterpret_cast<std::uint32_t&>(::dk::g_game_tech_override) = 100;
    ::dk::tactics_settings.tooltip_delay = 800;
    ::dk::transport_options.serial_baud = 38400;
    ::dk::logging_options.mask = 0;
    std::memcpy(::dk::logging_options.path, original_data::str_005D65D0, 12);
    ::dk::logging_options.options = 0;
    logging_options.reserved_a = logging_options.to_file = logging_options.to_mono = logging_options.reserved_b = 0;
    reinterpret_cast<std::uint32_t&>(::dk::logging_options.mono_columns) = 1000;
    reinterpret_cast<std::uint32_t&>(::dk::logging_options.mono_rows) = 3;
}

void CFG_ParseEngineSetup() {
    char game[0x40];
    char home[0x40];
    char scenario[0x40];
    char cd_mode[0x50];
    read_string(original_data::str_005D662C, original_data::str_005D6620, original_data::str_005D6618, game, sizeof(game));
    read_string(original_data::str_005D6644, original_data::str_005D663C, original_data::str_005D6638, home, sizeof(home));
    reinterpret_cast<std::int32_t&>(::dk::tactics_settings.sound_cache_kb) = read_int(original_data::str_005D665C, original_data::str_005D6650, 256, 0, INT32_MAX);
    read_string(original_data::str_005D667C, original_data::str_005D6670, original_data::str_005D6668, scenario, sizeof(scenario));
    read_string(original_data::str_005D6694, original_data::str_005D668C, original_data::str_005D6688, ::dk::tactics_save_state.briefing_directory, 13);

    auto& recording = ::dk::tactics_run_options.close_statistics;
    recording = static_cast<std::uint8_t>(read_int(original_data::str_005D66B8, original_data::str_005D66A0, 0, 0, 1));
    if (recording) {
        auto* path = tactics_benchmark_paths.statistics;
        read_string(original_data::str_005D66E0, original_data::str_005D66D0, original_data::str_005D66C4, path, 0x104);
        auto* stream = reinterpret_cast<_iobuf*>(::dk::FOPEN(path, original_data::str_005D66EC));
        ::dk::tactics_run_options.statistics_file = stream;
        if (!stream) {
            recording = 0;
        }
    }
    auto& playback = ::dk::tactics_run_options.benchmark_enabled;
    playback = static_cast<std::uint8_t>(read_int(original_data::str_005D6704, original_data::str_005D66F0, 0, 0, 1));
    if (playback) {
        auto* path = tactics_benchmark_paths.playback;
        read_string(original_data::str_005D672C, original_data::str_005D671C, original_data::str_005D6710, path, 0x104);
        auto* stream = reinterpret_cast<_iobuf*>(::dk::FOPEN(path, original_data::str_005D6738));
        ::dk::tactics_run_options.benchmark_file = stream;
        if (!stream) {
            playback = 0;
            // The original calls this on the failed-open path, not on success.
            ::dk::tactics_run_options.benchmark_next_cycle = ::dk::Orders_ReadUnitCycle(stream);
        }
    }
    reinterpret_cast<std::int32_t&>(::dk::tactics_run_options.benchmark_cycles) = read_int(original_data::str_005D6748, original_data::str_005D673C, 0, 0, INT32_MAX);
    reinterpret_cast<std::uint8_t&>(::dk::tactics_run_options.digital_enabled) = static_cast<std::uint8_t>(read_int(original_data::str_005D6764, original_data::str_005D6754, 1, 0, 1));
    reinterpret_cast<std::uint8_t&>(::dk::tactics_run_options.redbook_enabled) = static_cast<std::uint8_t>(read_int(original_data::str_005D6780, original_data::str_005D6770, 1, 0, 1));
    ::dk::tactics_run_options.state_messages = static_cast<std::uint8_t>(read_int(original_data::str_005D67A0, original_data::str_005D678C, 0, 0, 1));
    read_string(original_data::str_005D67C0, original_data::str_005D67B8, original_data::str_005D67AC, cd_mode, sizeof(cd_mode));

    auto& check = ::dk::tactics_save_state.reserved;
    auto& original = reinterpret_cast<std::uint32_t&>(::dk::g_expansion_authorized);
    auto& expansion = reinterpret_cast<std::uint32_t&>(::dk::g_original_authorized);
    auto& extra = reinterpret_cast<std::uint32_t&>(::dk::g_check_game_cd);
    if (equal(cd_mode, original_data::str_005D67CC)) {
        expansion = 0;
        check = 1;
        original = 1;
        extra = 1;
    } else if (equal(cd_mode, original_data::str_005D67D8)) {
        original = 0;
        check = 1;
        expansion = 1;
        extra = 1;
    } else if (equal(cd_mode, original_data::str_005D67E4)) {
        check = 1;
        original = 0;
        expansion = 0;
        extra = 0;
    } else if (equal(cd_mode, original_data::str_005D67EC)) {
        check = 0;
        original = 0;
        expansion = 0;
        extra = 0;
    } else {
        report(original_data::str_005D67F4, 483, 2, original_data::str_005D6818, cd_mode);
    }

    const auto make = &::dk::Utils_MakeFN;
    make(::dk::tactics_save_state.installation_directory, home, original_data::str_005D6868, original_data::str_005D6864, original_data::str_005D6860, original_data::str_005D685C);
    make(::dk::tactics_save_state.data_directory, ::dk::tactics_save_state.installation_directory, game, original_data::str_005D6874, original_data::str_005D6870, original_data::str_005D686C);
    make(::dk::tactics_save_state.media_directory, ::dk::tactics_save_state.installation_directory, game, original_data::str_005D6880, original_data::str_005D687C, original_data::str_005D6878);
    make(::dk::tactics_save_state.multiplayer_directory, ::dk::tactics_save_state.data_directory, original_data::str_005D6898, original_data::str_005D6894, original_data::str_005D6890, original_data::str_005D688C);
    make(::dk::tactics_save_state.ai_directory, ::dk::tactics_save_state.data_directory, original_data::str_005D68B0, original_data::str_005D68AC, original_data::str_005D68A8, original_data::str_005D68A4);
    make(::dk::tactics_save_state.saves_directory, ::dk::tactics_save_state.working_directory, original_data::str_005D68C0, original_data::str_005D68BC, original_data::str_005D68B8, original_data::str_005D68B4);
    make(::dk::tactics_save_state.interface_directory, ::dk::tactics_save_state.media_directory, original_data::str_005D68D4, original_data::str_005D68D0, original_data::str_005D68CC, original_data::str_005D68C8);
    make(::dk::tactics_save_state.messages_directory, ::dk::tactics_save_state.data_directory, original_data::str_005D68E8, original_data::str_005D68E4, original_data::str_005D68E0, original_data::str_005D68DC);
    make(::dk::tactics_save_state.original_definitions, ::dk::tactics_save_state.data_directory, original_data::str_005D68FC, original_data::str_005D68F8, original_data::str_005D68F4, original_data::str_005D68F0);
    make(::dk::tactics_save_state.expansion_definitions, ::dk::tactics_save_state.data_directory, original_data::str_005D6910, original_data::str_005D690C, original_data::str_005D6908, original_data::str_005D6904);
    tactics_save_state.definition_root = nullptr;
    make(::dk::tactics_save_state.download_directory, ::dk::tactics_save_state.data_directory, original_data::str_005D6928, original_data::str_005D6924, original_data::str_005D6920, original_data::str_005D691C);
    make(::dk::tactics_save_state.transfers_directory, ::dk::tactics_save_state.data_directory, original_data::str_005D693C, original_data::str_005D6938, original_data::str_005D6934, original_data::str_005D6930);
    ::_mkdir(::dk::tactics_save_state.saves_directory);
    ::dk::Tactics_SetScenarioDir(1);
    ::dk::Tactics_SetScenarioName(scenario);

    struct Copy {
        char* output;
        const char* input;
        std::size_t size;
    };
    auto& state = tactics_save_state;
    const Copy files[]{
        {state.animation_file, original_data::str_005D6944, 12},
        {state.building_file, original_data::str_005D6950, 10},
        {state.damage_file, original_data::str_005D695C, 11},
        {state.effects_file, original_data::str_005D6968, 11},
        {state.overlays_file, original_data::str_005D6974, 12},
        {state.overlay_effects_file, original_data::str_005D6980, 11},
        {state.units_file, original_data::str_005D698C, 10},
        {state.weapons_file, original_data::str_005D6998, 11},
        {state.general_file, original_data::str_005D69A4, 12},
        {state.map_palette, original_data::str_005D69B0, 13},
        {state.radar_palette, original_data::str_005D69C0, 13},
    };
    for (const auto& file : files) {
        std::memcpy(file.output, file.input, file.size);
    }
}

void CFG_ParseLoggingVerbosity() {
    auto& mask = ::dk::logging_options.options;
    mask = 0;
    struct Mode {
        const char* section;
        const char* key;
        std::uint32_t bit;
    };
    constexpr Mode modes[]{
        {original_data::str_005D6A3C, original_data::str_005D6A24, 1}, {original_data::str_005D6A64, original_data::str_005D6A50, 2}, {original_data::str_005D6A90, original_data::str_005D6A78, 4},
        {original_data::str_005D6AB8, original_data::str_005D6AA4, 8}, {original_data::str_005D6AD8, original_data::str_005D6ACC, 16}, {original_data::str_005D6AFC, original_data::str_005D6AEC, 32}
    };
    for (const auto& mode : modes) {
        if (read_int(mode.section, mode.key, 0, 0, 1)) {
            mask |= mode.bit;
        }
    }
    if (!mask) {
        mask = 0xFF;
    }
}

void CFG_ParseMultiSerial() {
    auto& port = ::dk::transport_options.serial_port;
    port = 0;
    char text[0x40];
    read_string(original_data::str_005D6C98, original_data::str_005D6C90, original_data::str_005D6C88, text, sizeof(text));
    port_id(3, text, port);
    reinterpret_cast<std::int32_t&>(::dk::transport_options.serial_baud) = read_int(original_data::str_005D6CB4, original_data::str_005D6CAC, 38400, 0, 256000);
}

void CFG_ParseMultiModem() {
    auto& port = ::dk::transport_options.modem_port;
    port = 0x8000;
    char text[0x40];
    read_string(original_data::str_005D6CD8, original_data::str_005D6CD0, original_data::str_005D6CC8, text, sizeof(text));
    port_id(2, text, port);
    read_string(original_data::str_005D6CFC, original_data::str_005D6CF0, original_data::str_005D6CEC,
                transport_options.initialization, sizeof(transport_options.initialization));
    read_string(original_data::str_005D6D24, original_data::str_005D6D18, original_data::str_005D6D10, text, sizeof(text));
    ::dk::transport_options.dialing = equal(text, original_data::str_005D6D38)
        || equal(text, original_data::str_005D6D40) || equal(text, original_data::str_005D6D48);
}

bool Textfile_SaveGameplaySettings() {
    char text[0x14];
    const bool speed = write_int(original_data::str_005D6E44, original_data::str_005D6E38, tactics_settings.speed, text);
    const bool scroll = write_int(original_data::str_005D6E7C, original_data::str_005D6E70, tactics_settings.scroll_speed, text);
    const bool edge = write_int("Gameplay", "EdgeScroll", mouse_edge_scroll, text);
    const bool background = write_int("Gameplay", "RunInBackground", continue_in_background, text);
    const bool capture = write_int("Gameplay", "MouseCapture", Video_MouseCaptureEnabled(), text);
    return speed && scroll && edge && background && capture;
}

bool Textfile_SaveAudioSettings() {
    char text[0x14];
    const bool digital = write_int(original_data::str_005D6E9C, original_data::str_005D6E8C, tactics_settings.digital_volume, text);
    const bool music = write_int("Audio", "MusicVolume", music_volume, text);
    return digital && music;
}

namespace {
constexpr char display_section[] = "Display";
}

bool Textfile_LoadDisplaySettings(sdl_video::DisplaySettings& settings) {
    using sdl_video::DisplayMode;
    const int width = read_int(display_section, "Width", 0, 0, 32768);
    const int height = read_int(display_section, "Height", 0, 0, 32768);
    if (!width || !height) return false;
    settings.resolution = {width, height};
    settings.mode = static_cast<DisplayMode>(read_int(display_section, "Mode", 0, 0, static_cast<int>(DisplayMode::Fullscreen)));
    settings.scale = read_int(display_section, "Scale", 1, sdl_video::auto_scale, sdl_video::max_scale);
    settings.screen = profile_int(display_section, "Screen", 0);
    char filter_name[16];
    profile_string(display_section, "ScalingFilter", "OFF", filter_name, sizeof filter_name);
    settings.filter = sdl_video::ScalingFilter::Off;
    for (const auto filter : sdl_video::scaling_filters) {
        if (lstrcmpiA(filter_name, sdl_video::ScalingFilterName(filter)) == 0) {
            settings.filter = filter;
            break;
        }
    }
    return true;
}

bool Textfile_SaveDisplaySettings(const sdl_video::DisplaySettings& settings) {
    char text[0x14];
    const bool width = write_int(display_section, "Width", settings.resolution.width, text);
    const bool height = write_int(display_section, "Height", settings.resolution.height, text);
    const bool mode = write_int(display_section, "Mode", static_cast<int>(settings.mode), text);
    const bool scale = write_int(display_section, "Scale", settings.scale, text);
    const bool screen = write_int(display_section, "Screen", settings.screen, text);
    const bool filter = write_string(display_section, "ScalingFilter", sdl_video::ScalingFilterName(settings.filter));
    return width && height && mode && scale && screen && filter;
}

std::int32_t Textfile_SaveUserSettings() {
    char text[0x14];
    const bool gameplay = Textfile_SaveGameplaySettings();
    const bool brightness = write_int(original_data::str_005D6E60, original_data::str_005D6E54,
                                      ::dk::tactics_run_options.brightness, text);
    const bool visuals = write_int(display_section, "EnhancedVisuals", enhanced_visuals, text);
    return Textfile_SaveAudioSettings() && gameplay && brightness && visuals;
}

std::int32_t Textfile_ModifyPlayerName(const char* name) {
    return write_string(original_data::str_005D6EB8, original_data::str_005D6EAC, name);
}

std::int32_t Textfile_ModifyActiveNetServer(const char* server) {
    return write_string(original_data::str_005D6ED4, original_data::str_005D6EC4, server);
}

std::int32_t Textfile_ClearActiveNetServerScan() {
    return write_string(original_data::str_005D6EF4, original_data::str_005D6EE4, original_data::str_005D6EE0);
}

std::int32_t Textfile_SetActiveNetServerScan() {
    return write_string(original_data::str_005D6F14, original_data::str_005D6F04, original_data::str_005D6F00);
}

std::int32_t Textfile_ModifySerialSettings(const char* port, std::int32_t baud) {
    char text[0x14];
    write_string(original_data::str_005D6F28, original_data::str_005D6F20, port);
    return write_int(original_data::str_005D6F44, original_data::str_005D6F3C, baud, text);
}

std::int32_t Textfile_ModifyModemSettings(const char* port, const char* initialization,
                                                    std::int32_t tone) {
    write_string(original_data::str_005D6F60, original_data::str_005D6F58, port);
    write_string(original_data::str_005D6F80, original_data::str_005D6F74, initialization);
    return write_string(original_data::str_005D6FB0, original_data::str_005D6FA4, tone ? original_data::str_005D6F94 : original_data::str_005D6F9C);
}

void Textfile_ReadPhoneBook() {
    read_book(&modem_phone_book, original_data::str_005D6FC8, original_data::str_005D6FC4,
        original_data::str_005D6FE4, original_data::str_005D6FE0);
}

void Textfile_ReadAddressBook() {
    read_book(&internet_address_book, original_data::str_005D7000, original_data::str_005D6FFC,
        original_data::str_005D701C, original_data::str_005D7018);
}

void Textfile_WritePhoneBook() {
    write_book(modem_phone_book, original_data::str_005D7038, original_data::str_005D7034,
        original_data::str_005D7050, original_data::str_005D7064, original_data::str_005D7058,
        original_data::str_005D706C);
}

void Textfile_WriteAddressBook() {
    write_book(internet_address_book, original_data::str_005D7088, original_data::str_005D7084,
        original_data::str_005D70A0, original_data::str_005D70B8, original_data::str_005D70A8,
        original_data::str_005D70C0);
}

} // namespace dk
