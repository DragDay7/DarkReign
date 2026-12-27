#pragma once

#include "core/dk_structs.h"
#include <vector>

namespace dk {

class SaveWriter;
class SaveReader;
struct ProjectileArchive {
    struct Record {
        PROJECTILE value{};
        std::uint32_t type{}, owner{}, target{}, element{}, animation{}, range{}, sprite{};
    };
    std::vector<Record> projectiles;
};
bool Projectile_WriteArchive(SaveWriter& writer);
bool Projectile_ReadArchive(SaveReader& reader, ProjectileArchive& archive);
bool Projectile_ApplyArchive(const ProjectileArchive& archive);

std::int32_t Projectile_GetNextID();
void Projectile_SetNextID(std::int32_t id);

struct PROJECTILE_ID {
    PROJECTILE* ptr;
    std::int32_t id;
};

void Projectile_Debug(PROJECTILE* projectile);
void Projectile_Free(PROJECTILE* projectile);
void Projectile_Unlink(PROJECTILE* projectile);
void Weapon_Init();
void Weapon_Close();
void Weapon_InitType(WEAPON_TYPE* type);
WEAPON_TYPE* Weapon_NewType();
WEAPON_TYPE* Weapon_FindType(const char* name);
WEAPON_TYPE* Weapon_DefaultType();
int Weapon_UnitShootable(WEAPON_TYPE* type, UNIT* unit);
int Weapon_CanShoot(WEAPON_TYPE* type, TARGET* target);
int Weapon_TargetInRange(UNIT* unit, WEAPON_TYPE* type, TARGET* target, int allowance);
void Weapon_DoDamage(int x, int y, WEAPON_TYPE* type, int team, const PROJECTILE* vortex = nullptr);
void Weapon_ProcessHitToBuilding(BUILDING* building, PROJECTILE* projectile, int* experience);
float Weapon_GetDamage(PROJECTILE* projectile, int x, int y, int defense, int scale, int inset,
                                  int shield, int* damage, int* absorbed, int* shield_cost, int* immune);
void Projectile_PersistentExplode(PROJECTILE* projectile);
void Weapon_ProcessHit(PROJECTILE* projectile);
void Projectile_Explode(PROJECTILE* projectile);
void Weapon_SetupOffenseInfo(PROJECTILE* projectile);
int Weapon_MakeProjectile(PROJECTILE_ID* id, WEAPON_TYPE* type, const TARGET* target, PART* part);
void Weapon_UpdateProjectiles();
void Projectile_Update(PROJECTILE* projectile);
void ProjectileId_Clear(PROJECTILE_ID* id);
void ProjectileId_Setup(PROJECTILE_ID* id, PROJECTILE* projectile);
int ProjectileId_Valid(PROJECTILE_ID* id);
PROJECTILE* ProjectileId_Ptr(PROJECTILE_ID* id);
int ProjectileId_Id(PROJECTILE_ID* id);
void Save_GetProjectiles();

} // namespace dk
