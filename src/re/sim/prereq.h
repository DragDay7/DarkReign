#pragma once

#include "core/dk_structs.h"
#include <span>

namespace dk {

using PrereqId = std::uint16_t;

struct PrereqPermissionState {
    std::uint8_t prerequisites[9], can_make[9], plans[9], stolen[9];
};

std::size_t PREREQ_PermissionRowCount();
void PREREQ_CapturePermissions(std::span<PrereqPermissionState> rows);
void PREREQ_ApplyPermissions(std::span<const PrereqPermissionState> rows);

void PREREQ_Log(PrereqId id);
void PREREQ_Init();
void PREREQ_Done();
PrereqId* PREREQ_GetPrereqs(PrereqId id);
PrereqId* PREREQ_GetAllPrereqs(PrereqId id);
PrereqId* PREREQ_GetMakers(PrereqId id);
void PREREQ_Update(std::uint8_t team);
void PREREQ_Add(PrereqId id, std::uint8_t team);
void PREREQ_Remove(PrereqId id, std::uint8_t team);
std::uint8_t PREREQ_CanMake(PrereqId id, std::uint8_t team);
std::uint8_t PREREQ_HavePrereqs(PrereqId id, std::uint8_t team);
int PREREQ_HowMany(PrereqId id, std::uint8_t team);
int PREREQ_HowManyEquivalent(PrereqId id, std::uint8_t team);
std::uint8_t PREREQ_HavePlans(PrereqId id, std::uint8_t team);
std::uint8_t PREREQ_HaveStolen(PrereqId id, std::uint8_t team);
void PREREQ_GetRequirements(PrereqId id, std::uint8_t team, char** names, int* required, int* makers);
void PREREQ_StolePlans(PrereqId id, std::uint8_t team);
void PREREQ_LostPlans(PrereqId id, std::uint8_t team);
bool PREREQ_TestEquivalent(PrereqId id, int unused, PrereqId other);
bool PREREQ_HaveEquivalent(PrereqId id, std::uint8_t team);
PrereqId PREREQ_GetEquivalent(PrereqId id, std::uint8_t team);
void PREREQ_Search(PrereqId id, PrereqId** output);
void PREREQ_PruneDuplicates(PrereqId* ids);
void PREREQ_Prune(PrereqId* ids);
int PREREQ_MapPrereqIdToUnitId(int id);
int PREREQ_MapPrereqIdToBuildingId(int id);
PrereqId PREREQ_WhatIs(const char* name);
const char* PREREQ_MapPrereqIdtoName(PrereqId id);
bool PREREQ_CanThisMakeThat(PrereqId maker, PrereqId product, int unused);
bool PREREQ_IsBuilding(PrereqId id);
bool PREREQ_IsUnit(PrereqId id);
bool PREREQ_IsValid(PrereqId id);
BUILDING_TYPE* PREREQ_BuildingTypePtr(PrereqId id);
UNIT_TYPE* PREREQ_UnitTypePtr(PrereqId id);

} // namespace dk

// The original match for PREREQ_Log falls on the preceding jump table.
