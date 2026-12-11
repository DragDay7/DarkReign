#include "core/geom.h"
#include "core/crc32.h"
#include "io/cfile.h"
#include "core/id.h"
#include "core/line.h"
#include "core/str.h"
#include "io/packman.h"
#include "core/random.h"
#include "save/saveblk.h"
#include "save/saveptr.h"
#include "core/timer.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <iostream>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

std::uint32_t save_scalar(std::uint32_t scope, void* data, std::uint32_t type, std::uint32_t size) {
    require(scope == 1 && type == 3 && size == 4, "Scalar save protocol mismatch");
    const auto va = dk::portmaster::EnginePlatform::current().memory().encode(data);
    require(va == 0x006441A8U || va == 0x0070CB90U || va == 0x0070CB94U, "Unexpected save location");
    return va;
}

void check_save_relocation() {
    struct TrailRefs { dk::StoredData<void> head, tail; };
    static_assert(sizeof(TrailRefs) == 8);
    auto* trail = std::construct_at(static_cast<TrailRefs*>(dk::dk_malloc(sizeof(TrailRefs))));
    void* waypoint = dk::dk_malloc(24);
    require(trail && waypoint, "Save fixture allocation");
    auto& memory = dk::portmaster::EnginePlatform::current().memory();
    const auto old_point = memory.encode(waypoint);
    trail->head = waypoint;
    trail->tail = waypoint;
    dk::SaveBlock_Init();
    dk::SavePtr_Init();
    auto* node = dk::SaveBlock_NodeNew();
    node->address = waypoint;
    node->descriptor = 0x02600018U;
    dk::SaveBlock_NodeAdd(node);
    dk::SaveBlock_AssignIds();
    const auto id = node->id;
    require(id == 0xF2600003U, "Original save pointer block numbering changed");
    for (unsigned i = 0; i < 259; ++i) {
        void* field = i % 2 ? &trail->tail : &trail->head;
        dk::SavePtr_Add(&field);
    }
    unsigned collected = 0;
    for (auto* field = dk::SavePtr_First(); field; field = dk::SavePtr_Next()) ++collected;
    require(collected == 259, "Native save field cursor lost a page");
    trail->tail = trail;
    bool refused = false;
    try { dk::SavePtr_Relocate(true); }
    catch (const std::runtime_error&) { refused = true; }
    require(refused && trail->head.get() == waypoint && trail->tail.get() == trail,
            "Unresolved save reference must not partially relocate the collection");
    trail->tail = waypoint;
    dk::SavePtr_Relocate(true);
    std::array<std::byte, 8> saved{};
    std::memcpy(saved.data(), trail, saved.size());
    require(dk::portmaster::load_word(saved.data()) == id &&
            dk::portmaster::load_word(saved.data() + 4) == id, "Native save references were not tagged");
    dk::SavePtr_Shutdown();
    dk::SaveBlock_Shutdown();
    dk::dk_free(&waypoint);
    void* previous_trail = trail;
    dk::dk_free(&previous_trail);

    waypoint = dk::dk_malloc(24);
    trail = std::construct_at(static_cast<TrailRefs*>(dk::dk_malloc(sizeof(TrailRefs))));
    require(memory.encode(waypoint) != old_point, "Allocation reused a saved reference");
    std::memcpy(trail, saved.data(), saved.size());
    dk::SaveBlock_Init();
    node = dk::SaveBlock_NodeNew();
    node->address = waypoint;
    node->id = id;
    node->descriptor = 0x02600018U;
    dk::SaveBlock_NodeAddId(node);
    dk::SavePtr_Init();
    for (void* field : {&trail->head, &trail->tail, &trail->head}) dk::SavePtr_Add(&field);
    const auto mismatched = id ^ 0x00100000U;
    dk::portmaster::store_word(&trail->tail, mismatched);
    refused = false;
    try { dk::SavePtr_Relocate(false); }
    catch (const std::runtime_error&) { refused = true; }
    require(refused && dk::portmaster::load_word(&trail->head) == id &&
            dk::portmaster::load_word(&trail->tail) == mismatched,
            "Mismatched save reference must not partially relocate the collection");
    dk::portmaster::store_word(&trail->tail, id);
    dk::SavePtr_Relocate(false);
    require(trail->head.get() == waypoint && trail->tail.get() == waypoint, "Native save reference relocation");
    dk::SavePtr_Shutdown();
    dk::SaveBlock_Shutdown();
    dk::dk_free(&waypoint);
    void* current_trail = trail;
    dk::dk_free(&current_trail);
}

void check_packman() {
    require(dk::PackMan_Init() == 1, "PackMan initialization");
    std::int32_t sounds, expansion, sprites, sprites_expansion;
    require(dk::PackMan_RegisterClass("sounds", &sounds) && dk::PackMan_RegisterClass("SoundsEx", &expansion) &&
            dk::PackMan_RegisterClass("sprites", &sprites) && dk::PackMan_RegisterClass("SpritesEx", &sprites_expansion),
            "Native pack classes");
    dk::PackMan_AddConfig("dark", "packman.cfg");
    dk::PackMan_AddConfig("dark", "packMNex.cfg");
    char terrain[260]{};
    require(dk::PackMan_GetTerrainDir("dark", "packman.cfg", "JuNgLe", terrain, sizeof(terrain)) &&
            std::strcmp(terrain, "dark\\graphics\\jungle") == 0, "Native INI base path");
    require(dk::PackMan_GetTerrainDir("dark", "packmnex.cfg", "ALIEN", terrain, sizeof(terrain)) &&
            std::strcmp(terrain, "dark\\graphics\\alien") == 0, "Native INI Expansion path");
    char definition[260]{};
    dk::set_packman_edition(true);
    require(std::strcmp(dk::PackMan_MakeFullPath("dark", "$DEFTXT\\GENERAL.txt", definition, sizeof(definition)),
                        "dark\\deftxtex\\GENERAL.txt") == 0, "Native rules root");
    auto* loose = dk::PackMan_OpenFile(definition, &sprites_expansion);
    require(loose && dk::PackMan_FileLen(loose) != 0, "Native Expansion rules read");
    dk::PackMan_CloseFile(loose);

    auto* base = dk::PackMan_OpenFile("gxCLKoc0.wav", &sounds);
    auto* exp = dk::PackMan_OpenFile("cRaZyLAF.WAV", &expansion);
    require(base && exp && dk::PackMan_FileLen(base) == 600 && dk::PackMan_FileLen(exp) == 32812,
            "Native game and expansion class sizes");
    std::array<char, 640> wave{};
    require(dk::PackMan_ReadFile(wave.data(), wave.size(), base) == 600 &&
            dk::PackMan_ReadFile(wave.data(), wave.size(), base) == 0, "Packed reads clip at member boundary");
    dk::PackMan_CloseFile(base);
    for (const auto* path : {"dark/sndfx/gxCLKoc0.wav", "dark\\sndfx\\gxCLKoc0.wav"}) {
        auto* packed = dk::PackMan_OpenFile(path, &sounds);
        require(packed && dk::PackMan_FileLen(packed) == 600, "Packed path separator lookup");
        dk::PackMan_CloseFile(packed);
    }
    require(dk::PackMan_ReadFile(wave.data(), 12, exp) == 12 &&
            std::memcmp(wave.data(), "RIFF", 4) == 0 && std::memcmp(wave.data() + 8, "WAVE", 4) == 0,
            "Existing archive stream survives unrelated close");
    dk::PackMan_CloseFile(exp);
    require(dk::PackMan_CRC_Class(&sounds) != 0, "Stock archive CRC dispatch");
    dk::PackMan_Done();
}

void write_fixture_save() {
    auto* file = dk::Cfile_Construct();
    require(dk::Cfile_Create(file, ".\\SAVE\\Canceled.SAV", 0) &&
            dk::Cfile_Puti(file, 0xFFFFFFFFU) == 1, "Prepare canceled CFILE save");
    dk::Cfile_Discard(file);
    require(!dk::Cfile_Open(file, "save\\canceled.sav"), "Canceled save was published");
    require(dk::Cfile_Create(file, "SAVE\\Fixture.SAV", 0), "Create new disposable CFILE save");
    const std::array<std::uint8_t, 3> sample{2, 5, 9};
    require(dk::Cfile_Puti(file, 0x4C504D50U) == 1 &&
            dk::Cfile_PutBlock(file, sample.data(), sample.size()) == sample.size() &&
            dk::Cfile_Close(file), "Publish disposable CFILE save");
    dk::Cfile_Destruct(file);
}

void read_fixture_save() {
    auto* file = dk::Cfile_Construct();
    require(!dk::Cfile_Create(file, "save\\FIXTURE.SAV", 0), "CFILE would overwrite a preexisting save");
    require(dk::Cfile_Open(file, "save\\FIXTURE.SAV"), "Reopen persisted CFILE save");
    std::array<std::uint8_t, 5> bytes{0xA5, 0xA5, 0xA5, 0xA5, 0xA5};
    require(dk::Cfile_Geti(file) == 0x4C504D50U &&
            dk::Cfile_GetBlock(file, bytes.data(), bytes.size()) == 1 &&
            bytes == std::array<std::uint8_t, 5>{2, 5, 9, 0, 0} &&
            dk::Cfile_Close(file), "Read persisted CFILE save without corruption");
    dk::Cfile_Destruct(file);
}
}

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) {
        std::fputs("usage: native-core-probe <gamedata directory> [write-save|read-save]\n", stderr);
        return 2;
    }
    try {
        dk::portmaster::EnginePlatform engine(argv[1]);
        if (argc == 3) {
            const std::string_view mode(argv[2]);
            if (mode == "write-save") write_fixture_save();
            else if (mode == "read-save") read_fixture_save();
            else throw std::invalid_argument("Unknown CFILE probe mode");
            std::puts("Native CFILE disposable save check: PASS");
            return 0;
        }
        dk::install_pack_io(engine);
        dk::install_packman_io(engine);
        dk::seed_packman_probe_paths();
        engine.bind(0x0048E300U, &save_scalar);
        dk::Id_Reset();
        require(dk::Id_New() == 0 && dk::Id_New() == 1 && dk::Save_GetId() == 0x006441A8U, "ID generation or dispatch");
        dk::Random_SyncInit(0);
        dk::Random_NonSyncInit(0);
        require(dk::Random_Sync(100) == 31 && dk::Random_NonSync(100) == 31 &&
                dk::Save_GetRandom() == 0x0070CB90U, "Original RNG semantics");
        require(dk::Geom_Cos(0) == 1.0f && dk::Geom_VectorMagnitude(&std::array{dk::VECTOR2{3, 4}}[0]) == 5.0,
                "Translated geometry/table");
        check_save_relocation();
        require(dk::CRC32_buff("123456789", 9) == 0xFC891918U, "Game CRC from GOG table");
        const auto start = dk::Timer_get_ms();
        dk::Timer_Wait(3);
        require(dk::Timer_time_lapsed_ms(start, 3, nullptr) && dk::Timer_GetCycles() == 0,
                "Native monotonic timer and separate simulation cycle counter");
        dk::map_width() = 12;
        char text[16]{};
        dk::strtrim(text, " \t\t ");
        require(text[0] == '\0', "Trim all whitespace without looking before the buffer");
        dk::strtrim(text, " \tstock\t ");
        require(std::string_view(text) == " \tstock", "Legacy strtrim keeps leading whitespace");
        dk::strltrim(text, text);
        dk::strconcat(sizeof(text), text, ".cfg", static_cast<const char*>(nullptr));
        require(std::string_view(text) == "stock.cfg", "Native trim and variadic string append");
        dk::strpad(text, 11, 'l', '_');
        require(std::string_view(text) == "__stock.cfg", "Native overlapping left pad");
        dk::map_height() = 10;
        require(dk::Line_Init() && dk::Line_GetHyps(3, 4, __FILE__, __LINE__) == 500,
                "Wrapped map row offsets and fixed-width engine distances");
        require(dk::Line_Seen(1, 1, 2, 9, 1, 2), "Flat terrain unexpectedly blocks line of sight");
        dk::Line_GetElement(4, 1, __FILE__, __LINE__)->height_word = 8;
        require(!dk::Line_Seen(1, 1, 2, 9, 1, 2), "Raised terrain failed to block line of sight");
        dk::Line_Closedown();

        dk::Pack_Init();
        const auto base = dk::Pack_Open("$GAME\\shell\\sounds.ftg");
        const auto expansion = dk::Pack_Open("$GAME\\sndfx\\SOUNDSEX.FTG");
        require(base >= 0 && expansion > base, "Base/expansion stock FTG open");
        dk::PackFileMatch base_match{}, expansion_match{};
        require(dk::Pack_FindInPackfile(base, "BRIDGE.WaV", &base_match) == 1 &&
                dk::Pack_FindInPackfile(expansion, "CRAZYlaf.wav", &expansion_match) == 1,
                "Original mixed-case FTG names");
        require(base_match.size == 87678 && expansion_match.size == 32812, "Original FTG directory sizes");
        dk::Pack_Close(expansion);
        char wave[12]{};
        require(std::fread(wave, 1, sizeof(wave), base_match.stream) == sizeof(wave) &&
                std::memcmp(wave, "RIFF", 4) == 0 && std::memcmp(wave + 8, "WAVE", 4) == 0,
                "Retained base stream did not read WAVE after closing expansion");
        require(dk::Pack_Done() == 0, "FTG shutdown");
        check_packman();
        std::puts("Native RE timing, ID/RNG/CRC/geometry, save block/page relocation and stock PackMan: PASS");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
