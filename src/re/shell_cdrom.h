#pragma once

namespace dk {

// Patched callable entry at 0x005884F0 returns zero. The original scanner
// survives only as an unreachable body with the interior pin 0x00588500.
int CD_GetCDDrives();
char CD_CDDriveLetter();
const char* CD_GetVolumeName(char drive);
int CD_SelectVolume(const char* label);

} // namespace dk
