#include "audio/codemsg.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"

#include "audio/gamemsg.h"

namespace dk {
namespace {

inline auto& code_messages() noexcept { return ::dk::game_message_slots; }

// The original calls and stores in ascending slot order. It sometimes loads
// ECX for the next lookup before storing the current lookup's EAX.
constexpr const char* message_symbols[] = {
    original_data::str_005EF55C, original_data::str_005EF56C, original_data::str_005EF57C, original_data::str_005EF590, original_data::str_005EF5A4, original_data::str_005EF5B8,
    original_data::str_005EF5CC, original_data::str_005EF5DC, original_data::str_005EF5EC, original_data::str_005EF5FC, original_data::str_005EF610, original_data::str_005EF620,
    original_data::str_005EF634, original_data::str_005EF644, original_data::str_005EF658, original_data::str_005EF670, original_data::str_005EF684, original_data::str_005EF698,
    original_data::str_005EF6AC, original_data::str_005EF6BC, original_data::str_005EF6C8, original_data::str_005EF6D8, original_data::str_005EF6E8, original_data::str_005EF6FC,
    original_data::str_005EF70C, original_data::str_005EF718, original_data::str_005EF72C, original_data::str_005EF740, original_data::str_005EF750, original_data::str_005EF760,
    original_data::str_005EF770, original_data::str_005EF784, original_data::str_005EF794, original_data::str_005EF7A8, original_data::str_005EF7BC, original_data::str_005EF7CC,
    original_data::str_005EF7E0, original_data::str_005EF7F0, original_data::str_005EF804, original_data::str_005EF818, original_data::str_005EF82C, original_data::str_005EF840,
    original_data::str_005EF854, original_data::str_005EF868, original_data::str_005EF87C, original_data::str_005EF890, original_data::str_005EF8A4, original_data::str_005EF8B8,
    original_data::str_005EF8C4, original_data::str_005EF8D4, original_data::str_005EF8E8, original_data::str_005EF8FC, original_data::str_005EF910, original_data::str_005EF920,
    original_data::str_005EF930, original_data::str_005EF944, original_data::str_005EF954, original_data::str_005EF960, original_data::str_005EF974, original_data::str_005EF984,
    original_data::str_005EF998, original_data::str_005EF9A8, original_data::str_005EF9BC, original_data::str_005EF9CC, original_data::str_005EF9DC, original_data::str_005EF9F0,
    original_data::str_005EFA00, original_data::str_005EFA14, original_data::str_005EFA24, original_data::str_005EFA38, original_data::str_005EFA48, original_data::str_005EFA60,
    original_data::str_005EFA70, original_data::str_005EFA8C, original_data::str_005EFAA4, original_data::str_005EFABC, original_data::str_005EFACC, original_data::str_005EFAE8,
    original_data::str_005EFB04, original_data::str_005EFB14, original_data::str_005EFB28, original_data::str_005EFB38, original_data::str_005EFB4C, original_data::str_005EFB60,
    original_data::str_005EFB78, original_data::str_005EFB88, original_data::str_005EFB9C, original_data::str_005EFBB0, original_data::str_005EFBC8, original_data::str_005EFBD8,
    original_data::str_005EFBE8, original_data::str_005EFBF8, original_data::str_005EFC0C, original_data::str_005EFC1C, original_data::str_005EFC30, original_data::str_005EFC40,
    original_data::str_005EFC54, original_data::str_005EFC68, original_data::str_005EFC78,
};

static_assert(sizeof(message_symbols) / sizeof(*message_symbols) == sizeof(code_messages()) / sizeof(GAME_MSG*));

} // namespace

void CodeMsg_SetMessages() {
    const auto lookup = &::dk::GameMsg_SymToData;
    std::size_t index = 0;
    for (const auto symbol : message_symbols) {
        code_messages()[index++] = lookup(symbol);
    }
}

void CodeMsg_Init() { CodeMsg_Close(); }

void CodeMsg_Close() {
    for (auto& message : code_messages()) message = nullptr;
}

} // namespace dk
