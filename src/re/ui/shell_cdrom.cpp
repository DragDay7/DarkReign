#include "ui/shell_cdrom.h"

#include "core/dk_data.h"
#include "platform/dk_platform.h"

#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {


namespace {

char selected_cd_drive_storage{};
inline auto& selected_cd_drive() noexcept { return selected_cd_drive_storage; }
#ifdef _WIN32
char volume_name_storage[32]{};
inline auto& volume_name() noexcept { return volume_name_storage; }
#endif

} // namespace

int CD_GetCDDrives() {
    // 005884F0: xor eax, eax; ret. The on-disk patch bypasses drive enumeration.
    return 0;
}

char CD_CDDriveLetter() {
    return selected_cd_drive();
}

int CD_SelectVolume(const char*) {
    // The pinned 1.4 patch bypasses the volume lookup and selects ','.
    selected_cd_drive() = ',';
    return 1;
}

const char* CD_GetVolumeName(char drive) {
    (void)drive;
    return nullptr;
}

} // namespace dk
