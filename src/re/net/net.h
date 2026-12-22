#pragma once

#include <cstdint>
#include <span>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

using NetMessageCallback = void (*)(std::uint32_t, const char*, const char*);
using NetPauseCallback = void (*)(const char*, int);
using NetEventCallback = void (*)();

int NET_init(int topology);
int NET_done();
void NET_poll();
void NET_poll_thread();
void NET_poll_dethread();
int NET_multiplay();
void NET_register_message(NetMessageCallback callback);
void NET_register_pause(NetPauseCallback callback);
int NET_send_message2slot(int slot, std::uint32_t flags, const char* message);
int NET_send_message2id(std::uint16_t id, std::uint32_t flags, const char* message);
int NET_send_message2all(std::uint32_t flags, const char* message);
int NET_send_pause(int pause);
void NET_CRC_request();
void NET_CRC_dump(const std::uint32_t* checksums);
int NET_CRC_generate();
int NET_CRC_wait();
int NET_CRC_diff();
int NET_CRC_diff_default();
int NET_CRC_diff_slot(int slot);
const char* NET_CRC_message(int slot);
void NET_CD_request();
int NET_CD_wait();
int NET_ignore_add(const void* address);
int NET_ignore_del(const void* address);
int NET_ignore_test(const void* address);
void NET_kick();
void NET_disconnect_session();
int NET_send_playerinfo();
void NET_send_session();
void NET_send_round();
void NET_send_launch();
void NET_send_ping(std::uint16_t id);
void NET_send_trans_status(std::int32_t status);
void NET_send_trans_player_resp(std::int32_t response);
int NET_send_2id(std::uint16_t id, const void* packet, std::uint32_t size);
int NET_send_2allslots(const void* packet, std::uint32_t size);
void NET_handler_message(std::uint16_t id, const void* payload);
void NET_handler_session_info(std::uint16_t id, const void* payload);
void NET_handler_launch(std::uint16_t id, const void* payload);
void NET_handler_crc(std::uint16_t id, const void* payload);
bool NET_handler_round(std::uint16_t id, std::span<const std::uint8_t> packet);
void NET_handler_trans_status(std::uint16_t id, const void* payload);
void NET_handler_disc_req(std::uint16_t id);
void NET_handler_disc_resp(std::uint16_t id, const void* payload);

// Unmatched Net entry points reached by the bootstrap or ActivLink callers.
void NET_enumerate_ports(int topology);
int NET_port_exists(int index);
const char* NET_port_name(int index);
std::uint32_t NET_port_id(int index);
int NET_thread_finished();
void NET_disable_multiplayer();
void NET_register_transfer_complete(NetEventCallback callback);
void NET_register_session_lost(NetEventCallback callback);
void NET_register_kick(NetEventCallback callback);
void NET_request_initial_round();
void NET_request_initial_round_from(std::uint16_t id);
int NET_CD_slot_ok(int slot);
int NET_CD_slot_value_04(int slot);
int NET_CD_slot_value_08(int slot);
int NET_take_togran_changed();
int NET_take_handicap_changed();
void NET_handler_player_info(std::uint16_t id, const void* payload);
void NET_handler_initial_round_req(std::uint16_t id);
void NET_handler_initial_round_resp(std::uint16_t id, const void* payload);
int NET_report_scores();
int NET_check_result(int result, const char* operation, const char* source, int line);
void NET_clear_queue();

#define DK_NET_HELPER_BINDINGS(X) \
    X(0x0058D280U, NET_enumerate_ports, "ActivLink:Net.obj") \
    X(0x0058D350U, NET_port_exists, "ActivLink:Net.obj") \
    X(0x0058D360U, NET_port_name, "ActivLink:Net.obj") \
    X(0x0058D390U, NET_port_id, "ActivLink:Net.obj") \
    X(0x0058D3C0U, NET_thread_finished, "ActivLink:Net.obj") \
    X(0x0058D3E0U, NET_disable_multiplayer, "ActivLink:Net.obj") \
    X(0x0058D420U, NET_register_transfer_complete, "ActivLink:Net.obj") \
    X(0x0058D430U, NET_register_session_lost, "ActivLink:Net.obj") \
    X(0x0058D440U, NET_register_kick, "ActivLink:Net.obj") \
    X(0x0058EB70U, NET_request_initial_round, "ActivLink:Net.obj") \
    X(0x0058EC90U, NET_CD_slot_ok, "ActivLink:Net.obj") \
    X(0x0058ECC0U, NET_CD_slot_value_04, "ActivLink:Net.obj") \
    X(0x0058ECF0U, NET_CD_slot_value_08, "ActivLink:Net.obj") \
    X(0x0058ED20U, NET_take_togran_changed, "ActivLink:Net.obj") \
    X(0x0058ED40U, NET_take_handicap_changed, "ActivLink:Net.obj") \
    X(0x0058F570U, NET_handler_player_info, "ActivLink:Net.obj") \
    X(0x0058F850U, NET_handler_initial_round_req, "ActivLink:Net.obj") \
    X(0x0058F880U, NET_handler_initial_round_resp, "ActivLink:Net.obj") \
    X(0x0058F940U, NET_report_scores, "ActivLink:Net.obj") \
    X(0x0058FD90U, NET_check_result, "ActivLink:Net.obj") \
    X(0x0058FE00U, NET_clear_queue, "ActivLink:Net.obj")

} // namespace dk
