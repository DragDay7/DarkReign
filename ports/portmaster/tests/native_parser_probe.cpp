#include "core/genllist.h"
#include "io/packman.h"
#include "io/tfparse.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {

using namespace dk;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

using Parser = std::unique_ptr<TextfileParser, decltype(&Textfile_Close)>;

Parser open(const char* path, int packed = 0) {
    Parser parser(Textfile_Open(path, packed), Textfile_Close);
    if (!parser) throw std::runtime_error(std::string("Cannot open ") + path);
    return parser;
}

void rules(const char* path) {
    const auto parser = open(path);
    char peek[64]{};
    require(Textfile_PeekNextToken(parser.get(), peek, sizeof(peek)) &&
            std::string_view(peek) == "SetHealSpeed" && parser->line == 1,
            "Peeking past a stock comment changed parser state");
    struct Scalar { const char* name; int expected; };
    constexpr Scalar first[]{{"sethealspeed", 15}, {"SetHealCost", 0}, {"SetRepairSpeed", 15},
                             {"SetRepairCost", 0}, {"SetRearmSpeed", 100}};
    for (const auto& [name, expected] : first) {
        int result = -1;
        require(Textfile_GetInt1Function(parser.get(), name, &result) && result == expected,
                "Stock rules scalar value");
    }
    int tenacity = -1, preservation = -1, autonomy = -1;
    require(Textfile_GetInt3Function(parser.get(), "SetTactAI", &tenacity, &preservation, &autonomy) &&
            tenacity == 0 && preservation == 2 && autonomy == 1, "Stock rules tuple");
    constexpr Scalar last[]{{"SetInitialGameSpd", 30}, {"SetUnitResponseRadius", 3},
                            {"SetBuildingResponseRadius", 6}};
    for (const auto& [name, expected] : last) {
        int result = -1;
        require(Textfile_GetInt1Function(parser.get(), name, &result) && result == expected,
                "Stock rules tail value");
    }
    require(!Textfile_NextToken(parser.get(), peek, sizeof(peek)) && parser->eof, "Stock rules EOF");
}

void scenario(const char* path, std::string_view terrain, int tech) {
    const auto parser = open(path);
    int version{}, tech_level{}, team{};
    char name[64]{};
    require(Textfile_GetInt1Function(parser.get(), "SetVersion", &version) && version == 2 &&
            Textfile_GetStr1Function(parser.get(), "SetDefaultTerrain", name, sizeof(name)) && name == terrain &&
            Textfile_GetInt1Function(parser.get(), "SetTechLevel", &tech_level) && tech_level == tech &&
            Textfile_GetInt1Function(parser.get(), "SetTeam", &team) && team == 0 &&
            Textfile_GetBlockBegin(parser.get()), "Stock terrain and scenario prefix");
}

void integer_list() {
    auto* list = GLL_Create();
    require(list, "GLL allocation");
    constexpr std::array values{0, -1, INT32_MIN, INT32_MAX, 0x004D8000};
    char name[] = "{ 0 -1 -2147483648 2147483647 5079040 }";
    void* allocation = dk_malloc(sizeof(name));
    require(allocation, "Synthetic buffer allocation");
    auto* text = static_cast<char*>(allocation);
    std::copy_n(name, sizeof(name), text);
    TextfileParser parser{};
    parser.buffer = text;
    parser.cursor = text;
    parser.last = text + sizeof(name) - 2;
    parser.size = sizeof(name) - 1;
    require(Textfile_GetIntegerList(&parser, list) && list->count == 5, "Parse typed integer list");
    dk_free(&allocation);
    GLL_First(list);
    for (const auto expected : values) {
        require(GLL_GetInteger(list) == expected, "Numeric payload changed or treated as a reference");
        GLL_Next(list);
    }
    require(!list->current && list->position == 6, "GLL after-tail cursor");
    GLL_Goto(list, 2);
    require(GLL_GetInteger(list) == -1, "GLL reverse seek");
    GLL_Destroy(list, nullptr);

    list = GLL_Create();
    auto* first = static_cast<char*>(dk_malloc(8));
    require(list && first, "Pointer list fixture allocation");
    require(GLL_Add(list, first + 1) == 0 && GLL_Insert(list, first + 3) == 0 &&
            GLL_Get(list) == first + 3 && GLL_Remove(list) == first + 3 &&
            GLL_Get(list) == first + 1, "GLL checked interior pointer links and payload");
    require(GLL_Traverse(list, +[](void* item, std::int32_t at) {
                return static_cast<char*>(item) && at == 1 ? 5 : 0;
            }) == 5 &&
            GLL_Find(list, +[](const void* item, const void* key) {
                return item == key ? 0 : -1;
            }, first + 1) == 1, "GLL callback payloads and positions");
    const auto& memory = portmaster::EnginePlatform::current().memory();
    require(portmaster::load_word(&list->head) == memory.encode(list->head.get()) &&
            portmaster::load_word(&list->head->data_word) == memory.encode(first + 1),
            "GLL layout contains native pointers instead of engine reference words");
    GLL_Destroy(list, nullptr);
    allocation = first;
    dk_free(&allocation);
}

void packed_path(portmaster::EnginePlatform& platform) {
    install_pack_io(platform);
    install_packman_io(platform);
    seed_packman_probe_paths();
    PackMan_Init();
    struct Cleanup {
        ~Cleanup() { Textfile_ClearPackClass(); PackMan_Done(); }
    } cleanup;
    auto* class_id = reinterpret_cast<std::int32_t*>(va_to_addr(0x0074D6B0U));
    require(PackMan_RegisterClass("sounds", class_id) &&
            PackMan_AddPackFile("dark\\sndfx", "souNDS.ftg", class_id), "Stock packed parser fixture class");
    Textfile_SetPackClass(class_id);
    auto parser = open("gxCLKoc0.wav", 1);
    require(parser->size == 600 && *parser->cursor == 'R' && Textfile_NextChar(parser.get()) == 'I',
            "Packed open did not load the audited member and install interior references");
    require(!Textfile_Open("no-such-member.txt", 1), "Unexpected missing packed member fallback");
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2 && (argc != 3 || std::string_view(argv[2]) != "--packed")) {
        std::fputs("usage: native-parser-probe <private-gamedata-root> [--packed]\n", stderr);
        return 2;
    }
    portmaster::EnginePlatform platform(argv[1]);
    rules("dark\\DEFTXT\\general.txt");
    rules("dark/deftxtex/GENERAL.TXT");
    scenario("dark/scenario/fixed/m01f/m01f.scn", "Snow", 0);
    scenario("dark\\scenario\\fixed\\fgx1\\fgx1.scn", "Alien", 60);
    require(!Textfile_Open("dark\\deftxt\\no-such-file.txt", 0), "Unexpected loose-file fallback");
    integer_list();
    if (argc == 3) packed_path(platform);
    std::puts("PASS native textfile parser: base and expansion GENERAL.TXT, scenario terrain, typed GLL");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
