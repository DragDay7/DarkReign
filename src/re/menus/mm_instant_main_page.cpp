#include "menus/mm_instant_main_page.h"
#include "core/tactics.h"
#include "menus/mm_instant_entry.h"
#include "render/bmp.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "render/font.h"
#ifdef DARKREIGN_PORTMASTER
#include "platform/handheld_options.h"
#endif
#include "menus/mm_anet.h"
#include "menus/mm_asvr.h"
#include "menus/mm_inet.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_lan.h"
#include "net/net_session.h"
#include "ui/shell_chunks.h"
#include "io/tftact.h"
#include "core/tlog.h"

#include "platform/dk_platform.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace dk::mm_instant {
namespace {

inline auto& fonts() noexcept { return ::dk::mm_instant::active_menu.fonts; }
char player_name_storage[16]{};
inline auto& player_name() noexcept { return player_name_storage; }
auto& configured_name() noexcept { return network_identity.player_name; }
inline auto& startup_transport() noexcept { return ::dk::g_network_start_mode; }
inline auto& startup_pending() noexcept { return ::dk::g_launch_transport; }
inline auto& resume_session() noexcept { return ::dk::g_resume_network_session; }
auto& scan_servers() noexcept { return network_identity.scan_servers; }
inline auto& desktop() noexcept { return ::dk::mm_instant::active_menu.desktop; }
inline auto& main_page() noexcept { return ::dk::mm_instant::lobby_main_page; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }

constexpr int screen_width = 640;
constexpr int screen_height = 480;
constexpr std::size_t palette_offset = 16;
constexpr std::size_t pixels_offset = 800;
constexpr std::size_t single_size = pixels_offset + screen_width * screen_height;
constexpr char main_bitmap[] = "MM_MAIN.BMP";
constexpr char lan_title[] = "LOCAL NETWORK DISCOVERY";
constexpr std::array<const char*, 4> connection_backgrounds{main_bitmap, main_bitmap, main_bitmap, main_bitmap};

struct MappedChunkFile {
    SHELL_CHUNK_FILE file{};
    explicit MappedChunkFile(const std::filesystem::path& path) {
        chunkFileOpen(&file, path.string().c_str());
    }
    ~MappedChunkFile() { chunkFileClose(&file); }
    MappedChunkFile(const MappedChunkFile&) = delete;
    MappedChunkFile& operator=(const MappedChunkFile&) = delete;
};

std::uint32_t read_word(const std::uint8_t* bytes) {
    std::uint32_t word{};
    std::memcpy(&word, bytes, sizeof(word));
    return word;
}

bool decode_single(std::span<const std::uint8_t> source, std::span<std::uint8_t> output) {
    // LZIII: consume eight low-bit-first commands per control byte.
    unsigned control = 1;
    std::size_t written = 0;
    while (!source.empty()) {
        if (control == 1) {
            control = source.front() | 0x100U;
            source = source.subspan(1);
        }
        if (control & 1U) {
            if (source.empty() || written == output.size()) return false;
            output[written++] = source.front();
            source = source.subspan(1);
        } else {
            if (source.size() < 2) return false;
            const auto back = 4096U - (source[0] | ((source[1] & 15U) << 8));
            const auto count = 3U + (source[1] >> 4);
            if (back > written || count > output.size() - written) return false;
            for (unsigned i = 0; i < count; ++i, ++written)
                output[written] = output[written - back];
            source = source.subspan(2);
        }
        control >>= 1;
    }
    return written == output.size();
}

bool load_single(std::span<std::uint8_t> image) {
    const auto* data_directory = tactics_save_state.data_directory;
    const auto shell = std::filesystem::path(*data_directory ? data_directory : "dark") / "shell";
    const MappedChunkFile index(shell / "shell.rli");
    const MappedChunkFile data(shell / "shell.rld");
    constexpr unsigned header_size = 12;
    constexpr unsigned entry_size = 32;
    constexpr std::uint32_t tlf = 0x2E464C54;
    if (!index.file.bytes || !data.file.bytes || index.file.size < header_size ||
        read_word(index.file.bytes) != 0x2E524C49) return false;
    const auto count = read_word(index.file.bytes + 8);
    if (count > (index.file.size - header_size) / entry_size) return false;
    for (unsigned i = 0; i < count; ++i) {
        const auto* entry = index.file.bytes + header_size + entry_size * i;
        if (std::memcmp(entry, "single", sizeof("single")) != 0 || read_word(entry + 12) != tlf) continue;
        const auto offset = read_word(entry + 20);
        const auto packed = read_word(entry + 24);
        if (read_word(entry + 28) != image.size() || offset > data.file.size ||
            packed > data.file.size - offset || !decode_single({data.file.bytes + offset, packed}, image))
            return false;
        return read_word(image.data()) == tlf && read_word(image.data() + 4) == image.size() &&
               read_word(image.data() + 8) == 0x52474233 && read_word(image.data() + 12) == 776 &&
               read_word(image.data() + 784) == 0x5049584C &&
               read_word(image.data() + 788) == 16 + screen_width * screen_height &&
               read_word(image.data() + 796) == (screen_height << 16 | screen_width);
    }
    return false;
}

ButtonPoint point(int x, int y) {
    return {MakeNativePoint(0, 0).vtable, x, y};
}

void append(Layer* page, void* control) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(page), nullptr,
                             static_cast<mm_instant_ui::Object*>(control));
}

void add_label(Layer* page, const char* name, const char* title, LayerRect geometry,
               unsigned font_index, int alignment) {
    auto* label = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (label) {
        const auto rect = MakeNativeRect(geometry);
        label = ConstructStaticLabel(label, nullptr, name, nullptr, &rect, title,
                                     fonts()[font_index], alignment);
    }
    append(page, label);
}

struct ButtonStyle {
    const char* name;
    const char* title;
    LayerEvent event;
    LayerRect geometry;
    // Native constructs these right-to-left: active focus, active, normal focus, normal.
    std::array<const char*, 4> filenames;
    std::array<LayerRect, 4> source_rects;
    unsigned font_index;
};

void add_button(Layer* page, const ButtonStyle& style) {
    auto* button = static_cast<TIButton*>(AllocateObject(ti_button_size));
    if (button) {
        const auto first_font = style.font_index;
        auto* normal_font = fonts()[first_font];
        auto* focus_font = fonts()[first_font + 1];
        auto* active_font = fonts()[first_font + 2];

        // Keep both objects alive for each argument through the TIButton call.
        // Unwind in reverse construction order: bitmap then source string.
        struct BitmapArgument {
            String filename;
            Bitmap bitmap;
        };
        std::array<BitmapArgument, 4> args;
        for (std::size_t i = 0; i < args.size(); ++i) {
            auto& arg = args[i];
            const auto rect = MakeNativeRect(style.source_rects[i]);
            ConstructString(&arg.filename, nullptr, style.filenames[i]);
            arg.bitmap.flags = 0; // Construct/assign transfer only the low two bits.
            ConstructBitmap(&arg.bitmap, nullptr, &arg.filename, &rect, 0);
        }
        const auto rect = MakeNativeRect(style.geometry);
        button = ConstructTIButton(button, nullptr, style.name, style.event, &rect,
                                   &args[3].bitmap, &args[2].bitmap, &args[1].bitmap, &args[0].bitmap,
                                   style.title, normal_font, focus_font, active_font);
        for (auto i = args.size(); i != 0; --i) {
            DestroyBitmap(&args[i - 1].bitmap, nullptr);
            DestroyString(&args[i - 1].filename);
        }
    }
    append(page, button);
}

constexpr ButtonStyle connection_button(const char* name, const char* title, LayerEvent event, int y,
                                         unsigned font_index = 1) {
    const LayerRect rect{226, y, 188, 30};
    return {name, title, event, rect, connection_backgrounds, {rect, rect, rect, rect}, font_index};
}

constexpr std::array connection_rows{186, 238, 290};

void add_return_button(Layer* page, const char* title, LayerEvent event) {
    const auto pressed = point(0, 1);
    SetTIButtonPressOffset(&pressed, nullptr);
    add_button(page, {original_data::str_0060B3D8, title, event, {266, 410, 110, 32},
                      {original_data::str_0060B3A8, original_data::str_0060B3B4, original_data::str_0060B3C0, original_data::str_0060B3CC},
                      {{{220, 0, 110, 32}, {220, 0, 110, 32}, {110, 0, 110, 32}, {0, 0, 110, 32}}},
                      6});
    const auto cleared = point(0, 0);
    SetTIButtonPressOffset(&cleared, nullptr);
}

Layer* add_connection_page(Layer* root, const char* name) {
    auto* page = ConstructBitmapLayer(AllocateObject(sizeof(BitmapLayer)), name, main_bitmap,
                                      {0, 0, screen_width, screen_height}, {0, 0, 0, 0});
    auto& bitmap = reinterpret_cast<BitmapLayer*>(page)->bitmap;
    InitializeBitmap(&bitmap, nullptr);
    ApplyMultiplayerMainMenuCovers(bitmap.pixels);
    append(root, page);
    return page;
}

bool fits_button(const char* text, unsigned font_index) {
    for (unsigned state = 0; state < 3; ++state)
        if (Font_Width(text, fonts()[font_index + state]->index) > 188) return false;
    return true;
}

void show_page(Layer* const& page) {
    DesktopSetInvisible(desktop(), main_page());
    DesktopSetVisible(desktop(), page);
}

void popup(const char* key, const char* fallback) {
    MenuPopupError(ActiveMenu(), key, fallback);
}

template<int (* Start)()>
void connection(int event, Layer* const& page,
                const char* key, const char* fallback) {
    if (event == 0x12 && MainPageCheckName()) {
        if (Start()) show_page(page);
        else popup(key, fallback);
    }
}

} // namespace

bool ApplyMultiplayerMainMenuCovers(TILE_BITMAP* bitmap) {
    if (!bitmap || !bitmap->pixels || bitmap->width != screen_width || bitmap->height != screen_height)
        return false;
    std::vector<std::uint8_t> single(single_size);
    if (!load_single(single)) return false;

    const auto filename = std::filesystem::path(tactics_save_state.interface_directory) / desktop_assets / main_bitmap;
    std::uint8_t* colors{};
    int width{}, height{}, depth{};
    if (BMP_Read(filename.string().c_str(), nullptr, &colors, &width, &height, &depth) != 0 || !colors)
        return false;

    std::array<std::uint8_t, 256> remap{};
    for (unsigned index = 0; index < remap.size(); ++index) {
        const auto* rgb = single.data() + palette_offset + index * 3;
        int best = (std::numeric_limits<int>::max)();
        for (unsigned candidate = 0; candidate < remap.size(); ++candidate) {
            int distance = 0;
            for (unsigned channel = 0; channel < 3; ++channel) {
                const int delta = rgb[channel] - colors[candidate * 3 + channel];
                distance += delta * delta;
            }
            if (distance < best) {
                best = distance;
                remap[index] = static_cast<std::uint8_t>(candidate);
            }
        }
    }
    void* allocation = colors;
    dk_free(&allocation);

    const auto* pixels = single.data() + pixels_offset;
    for (const auto& cover : {LayerRect{204, 58, 232, 66}, LayerRect{204, 338, 232, 40}}) {
        for (int y = cover.y; y < cover.y + cover.height; ++y)
            for (int x = cover.x; x < cover.x + cover.width; ++x) {
                const auto offset = y * screen_width + x;
                bitmap->pixels[offset] = remap[pixels[offset]];
            }
    }
    return true;
}

void MainPageInit(Layer* root) {
    auto* page = add_connection_page(root, original_data::str_0060B188);
    main_page() = page;
    ::dk::NET_SESSION_console_set_name(configured_name());
    const char* name = ::dk::NET_SESSION_console_get_name();
    std::memcpy(player_name(), name, std::strlen(name) + 1);
    PopulateMainPageControls(page);
}

void PopulateMainPageControls(Layer* page) {
    add_label(page, original_data::str_0060B1A0, original_data::str_0060B198, {500, 460, 140, 20}, 4, 2); // 0056D115
    add_label(page, original_data::str_0060B1D0, original_data::str_0060B1B8, {160, 0, 320, 20}, 0, 1);     // 0056D189
    add_label(page, original_data::str_0060B1EC, "Player Name:", {226, 118, 188, 16}, 1, 0);

    auto* edit = static_cast<Edit*>(AllocateObject(edit_size));
    if (edit) {
        const auto rect = MakeNativeRect({226, 137, 188, 24});
        const auto offset = MakeNativePoint(5, 6);
        edit = ConstructEditBuffer(edit, nullptr, original_data::str_0060B204, nullptr, &rect, &offset, 0,
                                  player_name(), 0x401F, 0, 15, 15, fonts()[4]); // 0056D28D
    }
    append(page, edit);

    add_button(page, connection_button("MainActiveNet", "INTERNET", MainPageActiveNet, connection_rows[0]));
    const unsigned lan_font = fits_button(lan_title, 1) ? 1 : 4;
    const char* discovery_title = fits_button(lan_title, lan_font) ? lan_title : "LOCAL NETWORK";
    add_button(page, connection_button("MainLanDiscovery", discovery_title, MainPageLanDiscovery, connection_rows[1], lan_font));
    add_button(page, connection_button("MainInternet", "MANUAL IP", MainPageInternet, connection_rows[2]));

    // 0056E532 / 0056E851 copy these coordinates to the shared IPoint.
    add_return_button(page, original_data::str_0060B39C, MainPageReturn);
}

#ifdef DARKREIGN_PORTMASTER
namespace {

std::string option_title(HandheldOption option) {
    constexpr std::array captions{"Swap Bumpers/Triggers", "SWAP A/B X/Y", "FIXED 640X480"};
    std::string title = captions[static_cast<unsigned>(option)];
    const bool enabled = HandheldOptionEnabled(option);
    if (option == HandheldOption::swap_shoulders)
        title += enabled ? ": On" : ": Off";
    else
        title += enabled ? ": ON" : ": OFF";
    return title;
}

template<HandheldOption Option>
int toggle_option(mm_instant_ui::Object* object, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12) return 0;
    if (!SetHandheldOption(Option, !HandheldOptionEnabled(Option))) {
        MenuPopupError(ActiveMenu(), "HandheldOptionsSaveFailed", "Could not save handheld settings.");
        return 0;
    }
    auto* button = reinterpret_cast<TIButton*>(object);
    const auto title = option_title(Option);
    String result{};
    AssignString(&button->title, nullptr, &result, title.c_str());
    DestroyString(&result);
    DrawTIButton(button, nullptr, nullptr);
    return 0;
}

} // namespace

void HandheldOptionsPageInit(Layer* root) {
    auto* page = add_connection_page(root, "HandheldOptions");
    struct Row {
        const char* name;
        HandheldOption option;
        LayerEvent event;
    };
    constexpr std::array rows{
        Row{"SwapShoulders", HandheldOption::swap_shoulders,
            toggle_option<HandheldOption::swap_shoulders>},
        Row{"SwapFaces", HandheldOption::swap_face_buttons,
            toggle_option<HandheldOption::swap_face_buttons>},
        Row{"FixedResolution", HandheldOption::fixed_resolution,
            toggle_option<HandheldOption::fixed_resolution>},
    };
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        const auto title = option_title(row.option);
        add_button(page, connection_button(row.name, title.c_str(), row.event, connection_rows[i]));
    }
    add_return_button(page, original_data::str_0060B39C, [](mm_instant_ui::Object* object, int event, mm_instant_ui::Mouse*) {
        if (event == 0x12) ExitMenuFrom(reinterpret_cast<TIButton*>(object)->parent);
        return 0;
    });
}
#endif

int MainPageCheckName() {
    const std::size_t length = std::strlen(player_name());
    if (length < 3) {
        popup(original_data::str_0060B4C8, original_data::str_0060B4A0);
        return 0;
    }
    if (player_name()[0] == ' ') {
        popup(original_data::str_0060B4FC, original_data::str_0060B4D8);
        return 0;
    }
    if (player_name()[length - 1] == ' ') {
        popup(original_data::str_0060B53C, original_data::str_0060B518);
        return 0;
    }
    const auto name = &::dk::NET_SESSION_console_get_name;
    if (std::strcmp(name(), player_name()) != 0) {
        ::dk::NET_SESSION_console_set_name(player_name());
    }
    if (std::strcmp(name(), configured_name()) != 0) {
        std::memcpy(configured_name(), name(), std::strlen(name()) + 1);
        ::dk::Textfile_ModifyPlayerName(name());
    }
    return 1;
}

int MainPageInternet(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    connection<&::dk::mm_instant::MM_internet_start>(event, ::dk::mm_instant::transport_pages.internet_contact_page, original_data::str_0060B3E4, original_data::str_0060B3E0);
    return 0;
}

int MainPageActiveNet(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12 || !MainPageCheckName()) return 0;
    const bool scanning = scan_servers() != 0;
    const int result = ::dk::mm_instant::anet_page::MM_anet_start(scanning);
    if (Tactics_WindowCloseRequested()) return 0;
    if (result == 0) {
        if (scanning) {
            log_file() = original_data::str_0060B3F4;
            log_line() = 0x221;
            tlog(1, original_data::str_0060B424);
            popup(original_data::str_0060B448, original_data::str_0060B444);
        } else {
            popup(original_data::str_0060B45C, original_data::str_0060B458);
        }
        scan_servers() = 1;
        ::dk::Textfile_SetActiveNetServerScan();
    } else if (scanning || result == 2) {
        if (::dk::mm_instant::MM_anetsvr_start())
            show_page(::dk::mm_instant::transport_pages.server_page);
        else
            ::dk::mm_instant::anet_page::MM_anet_finish();
    } else if (result == 1) {
        show_page(::dk::mm_instant::transport_pages.online_page);
    }
    return 0;
}

int MainPageLanDiscovery(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12 && MainPageCheckName()) {
        if (LanStart()) show_page(lan_setup_page);
        else popup("MainNoLanDiscovery", "Unable to initialize Local Network Discovery (UDP).");
    }
    return 0;
}

int MainPageReturn(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12 && MainPageCheckName()) ExitMenuFrom(main_page());
    return 0;
}

void MainPagePoll(Mouse* mouse) {
    SetMenuPoll(nullptr);
    if (resume_session()) {
        if (!EnforceMenuCd(nullptr)) {
            ExitMenuFrom(main_page());
            return;
        }
        ShowMenuChatFrom(main_page());
    }
    LayerEvent callback = nullptr;
    switch (startup_transport()) {
    case 1: callback = MainPageActiveNet; break;
    case 2: callback = MainPageLanDiscovery; break;
    case 5: callback = MainPageInternet; break; // Command-line selector, not the topology ID.
    default: startup_pending() = 0; return;
    }
    startup_transport() = 0;
    callback(nullptr, 0x12, reinterpret_cast<mm_instant_ui::Mouse*>(mouse));
}

ButtonPoint* MainPageAssignPoint(ButtonPoint* destination, void*, ButtonPoint* result,
                                           const ButtonPoint* source) {
    destination->x = source->x;
    destination->y = source->y;
    *result = point(destination->x, destination->y);
    return result;
}

} // namespace dk::mm_instant
