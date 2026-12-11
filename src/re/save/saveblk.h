#pragma once

#include "core/dk_structs.h"

namespace dk {

void SaveBlock_NodeDel();
SAVE_BLOCK_NODE* SaveBlock_NodeUnlink();
void SaveBlock_NodeDelGlobal();
void SaveBlock_Init();
void SaveBlock_Shutdown();
SAVE_BLOCK_NODE* SaveBlock_NodeNew();
SAVE_BLOCK_NODE* SaveBlock_Rotate(const SAVE_BLOCK_NODE* key, SAVE_BLOCK_NODE* parent);
void SaveBlock_Split(const SAVE_BLOCK_NODE* key, SAVE_BLOCK_NODE* great, SAVE_BLOCK_NODE* grand,
    SAVE_BLOCK_NODE* parent, SAVE_BLOCK_NODE* current);
SAVE_BLOCK_NODE* SaveBlock_Insert(SAVE_BLOCK_NODE* node);
SAVE_BLOCK_NODE* SaveBlock_RotateId(const SAVE_BLOCK_NODE* key, SAVE_BLOCK_NODE* parent);
void SaveBlock_SplitId(const SAVE_BLOCK_NODE* key, SAVE_BLOCK_NODE* great, SAVE_BLOCK_NODE* grand,
    SAVE_BLOCK_NODE* parent, SAVE_BLOCK_NODE* current);
SAVE_BLOCK_NODE* SaveBlock_InsertId(SAVE_BLOCK_NODE* node);
void SaveBlock_InsertGlobals();
SAVE_BLOCK_NODE* SaveBlock_Search(const void* address);
std::uint32_t SaveBlock_ReferenceID(const void* address);
std::uint32_t SaveBlock_ReferenceID(const void* address, unsigned type);
void* SaveBlock_ResolveReference(std::uint32_t id, unsigned type);
void SaveBlock_NodeAddGlobal(SAVE_BLOCK_NODE* node);
void SaveBlock_NodeAdd(SAVE_BLOCK_NODE* node);
void SaveBlock_NodeAddId(SAVE_BLOCK_NODE* node);
void SaveBlock_FindPtr(void* slot, const void* field);
void SaveBlock_FindId(void* slot, const void* field);
SAVE_BLOCK_NODE* SaveBlock_FirstGlobal();
SAVE_BLOCK_NODE* SaveBlock_First();
SAVE_BLOCK_NODE* SaveBlock_Next();
int SaveBlock_Globals();
int SaveBlock_Count();
void SaveBlock_Discard();
void SaveBlock_GetDepth(const SAVE_BLOCK_NODE* node);
void SaveBlock_AssignIds();
std::uint32_t SaveBlock_TotalSize();
void SaveBlock_Stats();

} // namespace dk
