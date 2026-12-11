#pragma once

#include "core/dk_structs.h"

namespace dk {

int NET_SLOT_init();
int NET_SLOT_empty(int slot);
int NET_SLOT_valid(int slot);
int NET_SLOT_reset_console();
int NET_SLOT_set_empty(int slot);
int NET_SLOT_set_human(int slot);
int NET_SLOT_set_computer(int slot, int difficulty);
void NET_SLOT_quit(int slot);
int NET_SLOT_id2slot(std::uint16_t id);
int NET_SLOT_team2slot(int team);
std::uint16_t NET_SLOT_slot2id(int slot);
NET_SLOT_INFO* NET_SLOT_player_get_info(int slot);
void NET_SLOT_player_set_info(int slot, const NET_SLOT_INFO* info);
void NET_SLOT_console_set_slot(int slot);
int NET_SLOT_console_get_slot();
NET_SLOT_INFO* NET_SLOT_console_get_info();
void NET_SLOT_console_set_info(const NET_SLOT_INFO* info);
int NET_SLOT_send_update();
void NET_SLOT_set_ID(int slot, std::uint16_t id);
void NET_SLOT_set_type(int slot, int type);
void NET_SLOT_set_launch(int slot, std::uint8_t launch);
void NET_SLOT_set_clearance(int slot, std::uint8_t clearance);
void NET_SLOT_set_havemap(int slot, std::uint8_t havemap);
void NET_SLOT_set_side(int slot, std::int8_t side);
void NET_SLOT_set_start(int slot, std::int8_t start);
void NET_SLOT_set_team(int slot, std::int8_t team);
void NET_SLOT_set_color(int slot, std::uint8_t color);
void NET_SLOT_set_handicap(int slot, std::uint8_t handicap);
void NET_SLOT_set_relation(int slot, int other, std::uint8_t relation);
const char* NET_SLOT_get_name(int slot);
int NET_SLOT_get_ping(int slot);
std::uint16_t NET_SLOT_get_ID(int slot);
int NET_SLOT_get_type(int slot);
int NET_SLOT_get_launch(int slot);
std::uint8_t NET_SLOT_get_clearance(int slot);
int NET_SLOT_get_havemap(int slot);
std::int8_t NET_SLOT_get_side(int slot);
std::int8_t NET_SLOT_get_start(int slot);
std::int8_t NET_SLOT_get_team(int slot);
std::uint8_t NET_SLOT_get_color(int slot);
std::uint8_t NET_SLOT_get_handicap(int slot);
std::uint8_t NET_SLOT_get_relation(int slot, int other);
void NET_SLOT_console_set_ID(std::uint16_t id);
void NET_SLOT_console_set_launch(std::uint8_t launch);
void NET_SLOT_console_set_clearance(std::uint8_t clearance);
void NET_SLOT_console_set_havemap(std::uint8_t havemap);
void NET_SLOT_console_set_side(std::int8_t side);
void NET_SLOT_console_set_start(std::int8_t start);
void NET_SLOT_console_set_team(std::int8_t team);
void NET_SLOT_console_set_color(std::uint8_t color);
void NET_SLOT_console_set_handicap(std::uint8_t handicap);
void NET_SLOT_console_set_relation(int other, std::uint8_t relation);
std::int8_t NET_SLOT_console_get_start();
std::int8_t NET_SLOT_console_get_team();
std::uint16_t NET_SLOT_console_get_ID();

} // namespace dk
