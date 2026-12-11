#pragma once

#include "core/dk_structs.h"

namespace dk {

struct TextfileParser;

int Textfile_ReadDamageFile(TextfileParser* parser);
int Textfile_LoadDamageFile(const char* filename, int packed);
ANIM* Textfile_GetAnimType(TextfileParser* parser, char* name, int capacity);
EXPLOSION_TYPE* Textfile_GetExplType(TextfileParser* parser, char* name, int capacity);
int Textfile_ParseSetBooster(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetMovement(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetSpeed(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponIsEnergyWeapon(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponAttributes(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponDirectDamage(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanOnlyShootHumans(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanOnlyShootNonHumans(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanShootFlyer(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanShootGround(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanShootBuilding(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanShootGroundUnit(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanCancelBoosting(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCanShootIndirect(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetAnimation(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetSmokeExplosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetHitExplosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetFireExplosion(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetOffense(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetFireSound(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetHitSound(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponCopyWeapon(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponPersistentDamage(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponIsSmartCollateral(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ParseWeaponSetSelfDestruct(TextfileParser* parser, int consumed, WEAPON_TYPE* weapon);
int Textfile_ReadWeaponFile(TextfileParser* parser);
int Textfile_LoadWeaponFile(const char* filename, int packed);
int Textfile_GetRenderType(TextfileParser* parser, char* name, int capacity, int* render_type);
int Textfile_ParseExplPlayAnimation(TextfileParser* parser, int consumed, EXPLOSION_TYPE* explosion);
int Textfile_ParseDefineExplosionType(TextfileParser* parser, int consumed);
int Textfile_ParseAnimationTypeFrame(TextfileParser* parser, int consumed, ANIM* anim);
int Textfile_ParseAnimationTypeFrames(TextfileParser* parser, int consumed, ANIM* anim);
int Textfile_ParseAnimationTypeLink(TextfileParser* parser, int consumed, ANIM* anim);
int Textfile_ParseSetAnimationTypeSprite(TextfileParser* parser, int consumed, ANIM* anim);
int Textfile_ParseDefineAnimationType(TextfileParser* parser, int consumed);
int Textfile_ReadExplosionFile(TextfileParser* parser);
int Textfile_LoadAnimationFile(const char* filename, int packed);

} // namespace dk

// Frame and Link match inside their prologues; use the full entries.
