#include "platform/dk_platform.h"
#include "core/mlstring.h"
#include "tactics_setup.h"
#include "io/tftact.h"
#include "user_profile.h"

#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

template<class T>
T& cell(std::uintptr_t address) { return *reinterpret_cast<T*>(va_to_addr(address)); }

void require(bool result, const char* test) {
    if (!result) throw std::runtime_error(test);
}

void check_localization() {
    MLString_Init();
    struct Cleanup { ~Cleanup() { MLString_Shutdown(); } } cleanup;
    cell<std::int32_t>(0x0072BFE0U) = 1;
    const auto* table = MLString_Open("$GAME/local/mlstring.cfg", 0, 1);
    require(table && table->count > 100, "Load original localization table");
    require(std::string_view(MLString_KeyLookupPtr("IGI_BUUPGR", 1)) == "Upgrade", "Original localization key");
    const auto* addon = MLString_Open("$GAME/local/MlstrnEx.cfg", 0, 0);
    require(addon && addon->count > 0, "Load expansion localization table");
    MLString_CloseAddons();
    require(std::string_view(MLString_KeyLookupPtr("IGI_BUUPGR", 1)) == "Upgrade", "Keep persistent base table");
}
}

int main(int argc, char** argv) try {
    if (argc != 3) {
        std::fputs("usage: native-settings-probe <gamedata> write|read\n", stderr);
        return 2;
    }
    const std::string_view mode(argv[2]);
    if (mode != "write" && mode != "read") return 2;
    portmaster::EnginePlatform engine(argv[1]);
    portmaster::seed_tactics_paths();
    portmaster::seed_user_profile();
    require(Textfile_ParseINI(portmaster::user_profile_name), "Parse genuine tactics config");
    require(CFG_GetInt("EngineSetup", "SoundCache", 0, 0, 8192) == 256, "Read actual sound cache setting");
    require(std::string_view(&cell<char>(0x0074D9D6U)) == ".\\dark", "Stock asset path setup");
    require(std::string_view(&cell<char>(0x0074E300U)) == ".\\save", "Persistent save directory path");
    if (mode == "write") {
        require(cell<std::int32_t>(0x0074F28CU) == 30 && cell<std::int8_t>(0x0074F16EU) == 8 &&
                cell<std::uint16_t>(0x0074F2ACU) == 6 && cell<std::int32_t>(0x0074F2A8U) == 70,
                "Stock initial settings");
        cell<std::int32_t>(0x0074F28CU) = 27;
        cell<std::int8_t>(0x0074F16EU) = 3;
        cell<std::uint16_t>(0x0074F2ACU) = 15;
        cell<std::int32_t>(0x0074F2A8U) = 62;
        require(Textfile_SaveUserSettings(), "Write user settings");
        check_localization();
    } else {
        require(cell<std::int32_t>(0x0074F28CU) == 27 && cell<std::int8_t>(0x0074F16EU) == 3 &&
                cell<std::uint16_t>(0x0074F2ACU) == 15 && cell<std::int32_t>(0x0074F2A8U) == 62,
                "Restart picked up all four updated values without reseeding");
    }
    std::printf("PASS translated Tactics settings %s and port-local paths\n", argv[2]);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
