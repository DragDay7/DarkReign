#pragma once

#include "core/dk_data.h"
#include "menus/mm_instant_layers.h"
#include <cstdint>

namespace dk::mm_instant {

struct Layer;
struct ScrollItem;
struct TIButton;
struct ChatPositionMenu {
    Layer base;
    Layer* active;
    int* position;
    int toggle;
};
struct ChatSlot {
    int x, y, requested_type;
    Layer* left;
    Layer* right;
    std::uint8_t flags, colour, handicap_bits, relations[8], side_and_start, team_bits;
    int cached_latency;
    int index, side, team, alliance, handicap, handicap_limit, attempted;
    ScrollItem* player;
    Layer* type_menu;
    Layer* side_menu;
    Layer* team_menu;
    Layer* handicap_menu;
    Layer* alliance_menu;
    Layer* alliance_buttons[3];
    Layer* ready_icon;
    Layer* missing_map_icon;
    TIButton* start_button;
};
struct ChatLobbyState {
    Layer* page;
    Layer* return_page;
    int displayed_local_slot;
    void* team_label;
    void* map_menu;
    int selected_slot;
    int initial_refresh;
    void* color_buttons[8];
    Layer* description;
    int refresh_description;
    void* message_edit;
    void* recipient_menu;
    int recipient;
    void* preview;
    void* map_details;
    void* map_type;
    int giving, togran, handicaps, individual_play, fog, three_rigs, resource_visibility;
    int capacity, tech_level;
    Layer* map_mode;
    void* session_name;
    void* starting_credits;
    void* giving_menu;
    void* togran_menu;
    void* handicap_menu;
    void* alliance_menu;
    void* random_map_button;
    void* select_map_button;
    void* fog_menu;
    void* three_rigs_menu;
    void* manual_starts_menu;
    void* resource_visibility_menu;
    void* show_map_button;
    void* kick_button;
    void* capacity_menu;
    void* tech_menu;
};
inline ChatLobbyState chat_lobby{};
inline auto lobby_player_colors = original_data::menu_player_colors;

} // namespace dk::mm_instant
