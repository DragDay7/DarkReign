#pragma once

#include "core/dk_structs.h"

namespace dk {

struct TextfileParser;

void GameMsg_FreeSfxList(SOUND_EFFECT_NODE* node);
void GameMsg_FreeAllMessages();
GAME_MSG* GameMsg_AllocateNewMsg();
SOUND_EFFECT_NODE* GameMsg_AllocateNewSfx();
GAME_MSG* GameMsg_CreateNew(const char* symbol);
void GameMsg_SetIsSfx(GAME_MSG* msg, int enabled);
void GameMsg_SetSfxType(GAME_MSG* msg, int type);
void GameMsg_SetQueueSounds(GAME_MSG* msg, std::uint8_t enabled);
void GameMsg_SetType(GAME_MSG* msg, int type);
void GameMsg_SetTypeTime(GAME_MSG* msg, int time);
void GameMsg_SetForceString(GAME_MSG* msg, std::uint8_t enabled);
int GameMsg_GetMLString(GAME_MSG* msg);
int GameMsg_AddSoundEffect(GAME_MSG* msg, const char* filename);
int GameMsg_ParseCreateBlip(TextfileParser* parser, GAME_MSG* msg, int form);
int GameMsg_ParseCreateMsg(TextfileParser* parser, const char* symbol);
int GameMsg_ParseCommandFile(TextfileParser* parser);
int GameMsg_TriggerGameMsg(GAME_MSG* msg, const char* override_text, int x, int y);
GAME_MSG* GameMsg_SymToData(const char* symbol);
int GameMsg_TriggerStd(GAME_MSG* msg);
int GameMsg_TriggerVar(GAME_MSG* msg, ...);
int GameMsg_TriggerStdXY(GAME_MSG* msg, int x, int y);
int GameMsg_TriggerVarXY(GAME_MSG* msg, int x, int y, ...);
int GameMsg_Update();
void GameMsg_Close();
int GameMsg_Init();
void GameMsg_LoadDefinitionFiles();

// Wave 8: SetForceString (0x00462B30) is a three-byte store and one-byte RET.

} // namespace dk
