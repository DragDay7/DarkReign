#pragma once

#include "platform/dk_platform.h"

namespace dk {

struct AnetPlayerData {
    std::uint32_t length;
    std::uint16_t id;
    std::uint16_t key;
    void* data;
};

void NET_TRANS_reset();
int NET_TRANS_take_required();
int NET_TRANS_take_completed();
int NET_TRANS_take_received();
int NET_TRANS_take_abort();
int NET_TRANS_take_receive_response();
int NET_TRANS_status_player(int slot);
int NET_TRANS_status_player_slot(int slot);
int NET_TRANS_status_progress();
int NET_TRANS_status_total_progress();
void NET_TRANS_status_set_slot(int slot, int slot_status, int player_status);
void NET_TRANS_status_set_required();
void NET_TRANS_status_set_completed();
void NET_TRANS_status_set_abort();
void NET_TRANS_handle_player_response(std::uint16_t player, int response);
void NET_TRANS_reset_player_response(int transfer_slot);
int NET_TRANS_get_player_response(int transfer_slot);
int NET_TRANS_send(std::uint16_t player, const char* directory, const char* files);
int NET_TRANS_set_recv_dir(const char* directory);
int NET_TRANS_recv_complete(std::uint16_t sender, const AnetPlayerData* data);
int NET_TRANS_pack(const char* directory, const char* files, void* data, std::uint32_t* size);
int NET_TRANS_unpack(const char* directory, void* data);

} // namespace dk
