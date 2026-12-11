#include "io/tfendcnd.h"
#include "ai/ai.h"
#include "sim/endcond.h"
#include "core/genllist.h"
#include "world/region.h"
#include "sim/special_forces_record.h"
#include "io/tfparse.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dk;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

auto& memory() { return portmaster::EnginePlatform::current().memory(); }

using Parser = std::unique_ptr<TextfileParser, decltype(&Textfile_Close)>;
Parser open(const char* path) {
    Parser file(Textfile_Open(path, 0), &Textfile_Close);
    if (!file) throw std::runtime_error(std::string("Cannot read ") + path);
    return file;
}

struct InlineSource {
    TextfileParser parser{};
    portmaster::LegacyRef<void> bytes;
    explicit InlineSource(std::string_view input) : bytes(memory().allocate(input.size() + 1)) {
        auto* text = reinterpret_cast<char*>(memory().resolve(bytes.value, input.size() + 1));
        std::memcpy(text, input.data(), input.size());
        text[input.size()] = '\0';
        std::strcpy(parser.filename, "condition-probe");
        parser.size = input.size();
        parser.buffer = text;
        parser.cursor = text;
        parser.last = text + (input.empty() ? 0 : input.size() - 1);
        parser.eof = input.empty();
        parser.line = 1;
    }
    ~InlineSource() { memory().release(bytes); }
};

END_TREE* parse(const char* path, bool ai, int team) {
    const auto file = open(path);
    char token[64]{};
    require(Textfile_NextToken(file.get(), token, sizeof(token)) &&
            std::string_view(token) == (ai ? "DefineAICondTree" : "DefineEndCondTree"), "Wrong stock tree keyword");
    const auto parse_tree = orig_fn<decltype(&Textfile_ParseDefineCondTree)>(0x0049C750U);
    require(parse_tree(file.get(), ai, team) &&
            !Textfile_NextToken(file.get(), token, sizeof(token)), "Stock file did not close at the tree boundary");
    return Endcond_GetTree(team, ai);
}

template<class T> T* item(GLL* list, int index) {
    require(list && index >= 0 && index < list->count, "Missing ordered list item");
    auto* node = list->head.get();
    while (index--) node = node->next.get();
    return memory().get(portmaster::LegacyRef<T>{node->data_word});
}

template<class T> T* ref_at(const END_CRITERIA& item, unsigned offset) {
    const auto address = portmaster::load_word(reinterpret_cast<const std::byte*>(&item) + offset);
    return memory().get(portmaster::LegacyRef<T>{address});
}

void fixture_scenario_references(const char* path) {
    const auto file = open(path);
    char token[256]{};
    while (Textfile_NextToken(file.get(), token, sizeof(token))) {
        if (std::string_view(token) == "DefineRegion") {
            require(Textfile_ParseDefineRegion(file.get(), 1), "Stock region projection failed");
        } else if (std::string_view(token) == "DefineSpecialForces") {
            int id{}, team{};
            require(Textfile_GetArgumentBegin(file.get()) && Textfile_GetInteger(file.get(), token, &id) &&
                    Textfile_GetInteger(file.get(), token, &team) && Textfile_GetArgumentEnd(file.get()) &&
                    Textfile_GetBlockBegin(file.get()), "Stock special forces header failed");
            do {
                require(Textfile_NextToken(file.get(), token, sizeof(token)), "Stock special forces block truncated");
            } while (std::string_view(token) != "}");
            // Only group identity is consumed by this parser. Register the
            // authored ID/team, without placing actors or testing membership.
            // M04F lists group 202 twice, both times for the same team.
            if (const auto* group = AI_IdToSpecialForces(id)) {
                require(group->team == team, "Stock force ID has conflicting teams");
                continue;
            }
            InlineSource header("(" + std::to_string(id) + " " + std::to_string(team) + ") {}");
            require(Textfile_ParseDefineSpecialForces(&header.parser), "Cannot register stock force identity");
        }
    }
}

void reject(std::string_view source, std::string_view expected, int team = 3) {
    InlineSource input(source);
    auto* previous = Endcond_GetTree(team, false);
    bool rejected = false;
    try { Textfile_ParseDefineCondTree(&input.parser, 0, team); }
    catch (const std::exception& error) {
        const std::string_view message(error.what());
        rejected = message.starts_with("condition-probe:1 [end team " + std::to_string(team) + ", ") &&
                   message.find(expected) != std::string_view::npos;
    }
    require(rejected && Endcond_GetTree(team, false) == previous, "Invalid parser input published a partial tree");
}

void check() {
    Region_Init();
    AI_SpecialForcesInit();
    fixture_scenario_references("dark/scenario/FIXED/M01F/M01F.SCN");
    auto* m01 = parse("dark/scenario/FIXED/M01F/M01FP.END", false, 0);
    auto* m01_ai = parse("dark/scenario/FIXED/M01F/M01F.FSM", true, 1);
    require(m01 && m01->current == 1 && m01->states->count == 2 && m01_ai && m01_ai->states->count == 4,
            "M01F tree shapes differ");
    auto* first = item<END_STATE>(m01->states, 0);
    auto* condition = item<END_CONDITION>(first->conditions, 0);
    require(first->conditions->count == 2 && condition->arguments[3] == 50 &&
            std::string_view(condition->description) == "c1to2.txt" && condition->criteria->kind == 1,
            "M01F condition payload differs");
    auto* children = ref_at<GLL>(*condition->criteria, 4);
    auto* dead = item<END_CRITERIA>(children, 0);
    auto* ids = ref_at<GLL>(*dead, 0xC);
    require(children->count == 4 && dead->kind == 9 && ids->count == 6 &&
            ids->head->data_word == 103 && ids->tail->data_word == 87 &&
            item<END_CRITERIA>(children, 1)->kind == 28, "Authored criterion or integer-list order differs");

    Endcond_CloseInitialTrees();
    AI_SpecialForcesClose();
    Region_Shutdown();
    Region_Init();
    AI_SpecialForcesInit();
    fixture_scenario_references("dark/scenario/FIXED/FGX1/FGX1.scn");
    require(parse("dark/scenario/FIXED/FGX1/fgx1p.end", false, 1)->states->count == 1, "FGX1 player tree shape differs");
    auto* fgx_end = parse("dark/scenario/FIXED/FGX1/fgx1sh.end", false, 5);
    auto* fgx_ai = parse("dark/scenario/FIXED/FGX1/gbehave.fsm", true, 5);
    require(fgx_end->states->count > 1 && fgx_ai->states->count == 4, "FGX1 authored tree shapes differ");
    auto* released = item<END_STATE>(fgx_ai->states, 1)->action_lists[4].get();
    require(released && released->count == 1 && released->head->data_word == 1111,
            "Special forces release was not a stock integer payload");
    auto* branch = item<END_CONDITION>(item<END_STATE>(fgx_ai->states, 0)->conditions, 0)->criteria.get();
    auto* region = ref_at<END_CRITERIA>(*branch, 4);
    require(branch->kind == 31 && region->kind == 29 && ref_at<REGION>(*region, 0xC) == Region_FindRegionID(1493),
            "Region criterion lost the stock borrowed reference");
    require(parse("dark/scenario/FIXED/FGX1/fgx1sh.fsm", true, 0)->states->count == 1 &&
            parse("dark/aip/DEF_00_0.FSM", true, 7)->states->count == 3,
            "FGX1 secondary or fallback FSM shape differs");

    reject("(0) { DefineCondState() { DefineCondition(1 2 3 4 name) { BadCriterion() } } }", "BadCriterion");
    reject("(0) { DefineCondState() { BadAction() } }", "BadAction");
    reject("(0) { DefineCondState() { \"}\" }", "Unexpected quoted token");
    reject("(0) { DefineCondState() {}", "Unexpected end of file");
    reject("(0) { DefineCondState() { DefineCondition(1 2 3 4 name) { CritKillAll() }", "Unexpected end of file");
    reject("(0) { DefineCondState() { DefineCondition(1 2 3 4 name) { CritDestroyUnit() { 12", "Unexpected end of file");
    reject("(0) { DefineCondState() { DefineCondition(1 2 3 4 name) { CritAND() { CritDestroyUnit() { 12 13 }",
           "Unexpected end of file");
    reject("(0) { DefineCondState() {} }", "occupied", 1);
    InlineSource payload("(7) { Description(\"quoted tree label\") DefineCondState() { "
                         "SetFlag(3 True) BonusCredits(-1 100) BonusCredits(6 234) "
                         "SetMessageFile(brief.txt) StopMessages() SetAlliance(0 1 2 0 1 2 0 1) "
                         "DefineCondition(11 12 13 14 name) { CritEvalTeam(4) { CritFlag(3) } } } }");
    require(Textfile_ParseDefineCondTree(&payload.parser, 0, 3), "Rare legacy action payload failed");
    auto* custom = Endcond_GetTree(3, false);
    auto* cs = item<END_STATE>(custom->states, 0);
    auto* cc = item<END_CONDITION>(cs->conditions, 0);
    require(custom->unknown_0x0C == 7 &&
            std::string_view(static_cast<const char*>(custom->allocated_data.get())) == "quoted tree label" &&
            cc->arguments[0] == 11 && cc->arguments[1] == 13 &&
            cc->arguments[2] == 12 && cc->arguments[3] == 14 &&
            portmaster::load_word(item<std::byte>(cs->action_lists[6], 0)) == 3 &&
            portmaster::load_word(item<std::byte>(cs->action_lists[6], 1) + 4) == 234 &&
            portmaster::load_word(item<std::byte>(cs->action_lists[1], 0) + 4) == 1 &&
            std::string_view(reinterpret_cast<const char*>(cs->unknown_0x24 + 0x14)) == "brief.txt" &&
            portmaster::load_word(static_cast<const std::byte*>(cs->allocated_data.get()) + 8) == 4 &&
            cs->unknown_0x4C[0] == 1,
            "State control or condition argument layout differs");
    InlineSource time_limit("( Time_Limit ) { DefineCondState() {} }");
    require(Textfile_ParseDefineCondTree(&time_limit.parser, 0, 4) &&
            Endcond_GetTree(4, false)->unknown_0x0C == 0, "Stock Time_Limit root payload differs");
    Endcond_CloseInitialTrees();
    require(!Endcond_GetTree(0, false) && !Endcond_GetTree(5, true), "Condition teardown retained roots");
    AI_SpecialForcesClose();
    Region_Shutdown();
}

void corpus(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    const auto extension = [](const fs::path& path) {
        auto ext = path.extension().string();
        for (char& c : ext) if ('A' <= c && c <= 'Z') c += 'a' - 'A';
        return ext;
    };
    const auto scripts = [&](const fs::path& directory) {
        std::vector<fs::path> paths;
        for (const auto& entry : fs::recursive_directory_iterator(root / directory)) {
            const auto ext = extension(entry.path());
            if (entry.is_regular_file() && (ext == ".end" || ext == ".fsm"))
                paths.push_back(entry.path().lexically_relative(root));
        }
        std::sort(paths.begin(), paths.end());
        return paths;
    };
    auto scan = [&](const fs::path& directory, bool scenario) {
        std::size_t passed = 0, expected_rejections = 0, failed = 0;
        fs::path current;
        for (const auto& path : scripts(directory)) {
            try {
                if (current != path.parent_path()) {
                    AI_SpecialForcesClose();
                    Region_Shutdown();
                    Region_Init();
                    AI_SpecialForcesInit();
                    if (scenario) {
                        std::vector<fs::path> definitions;
                        for (const auto& entry : fs::directory_iterator(root / path.parent_path()))
                            if (entry.is_regular_file() && extension(entry.path()) == ".scn")
                                definitions.push_back(entry.path().lexically_relative(root));
                        require(definitions.size() == 1, "Expected one stock scenario definition");
                        fixture_scenario_references(definitions.front().c_str());
                    }
                    current = path.parent_path();
                }
                if (path == "dark/aip/TDEFEND.FSM") {
                    bool rejected = false;
                    try { parse(path.c_str(), true, 0); }
                    catch (const std::exception& error) {
                        rejected = std::string_view(error.what()).starts_with(
                            "dark/aip/TDEFEND.FSM:6 [AI team 0, Description]: Unexpected quoted token ");
                    }
                    require(rejected && !Endcond_GetTree(0, true),
                            "Malformed TDEFEND description did not reject without publishing a root");
                    ++expected_rejections;
                    continue;
                }
                const auto* tree = parse(path.c_str(), extension(path) == ".fsm", 0);
                require(tree, "No parsed tree");
                if (path == "dark/scenario/Mission/Tribewar/teamA.end")
                    require(!tree->states && tree->current == 1 &&
                            tree->unknown_0x08 == 0 && tree->unknown_0x0C == 0,
                            "Empty Tribewar END tree did not preserve stock fields");
                ++passed;
            } catch (const std::exception& error) {
                std::fprintf(stderr, "%s: %s\n", path.c_str(), error.what());
                ++failed;
            }
            Endcond_CloseInitialTrees();
        }
        AI_SpecialForcesClose();
        Region_Shutdown();
        std::printf("%s: %zu accepted, %zu expected rejection(s), %zu failed\n",
                    directory.c_str(), passed, expected_rejections, failed);
        require(passed + expected_rejections + failed == (scenario ? 220U : 30U) &&
                expected_rejections == (scenario ? 0U : 1U), "Stock corpus was incomplete");
        return failed;
    };
    const auto fallback_failures = scan("dark/aip", false);
    const auto scenario_failures = scan("dark/scenario", true);
    require(!fallback_failures && !scenario_failures, "Stock condition script checks failed");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2 && (argc != 3 || std::string_view(argv[2]) != "--corpus")) return 2;
    dk::portmaster::EnginePlatform platform(argv[1]);
    platform.bind(0x0049C750U, &dk::Textfile_ParseDefineCondTree);
    check();
    std::puts("PASS stock conditional tree parsing, ordered payloads and detached unwind");
    if (argc == 3) corpus(argv[1]);
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
