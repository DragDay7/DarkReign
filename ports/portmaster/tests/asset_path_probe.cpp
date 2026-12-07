#include "asset_path.h"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

class Fixture {
public:
    Fixture() {
        char name[] = "darkreign-path-test.XXXXXXXX";
        const auto* directory = mkdtemp(name);
        if (!directory) throw std::system_error(errno, std::generic_category(), name);
        root = directory;
    }
    ~Fixture() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    fs::path root;
};

void require(bool passed, const char* description) {
    if (!passed) throw std::runtime_error(description);
}

void put(const fs::path& file) {
    fs::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary);
    stream << "fixture";
    stream.close();
    require(stream.good(), "Could not create fixture asset");
}

template<class Exception>
void rejects(const fs::path& root, std::string_view name, std::string_view diagnostic) {
    try {
        close(dk::portmaster::open_asset(root, name));
    } catch (const Exception& error) {
        if (std::string_view(error.what()).find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Invalid asset path was accepted");
}

void fixture_cases() {
    const Fixture fixture;
    const auto root = fixture.root / "gamedata";
    put(root / "Dark/Graphics/SPRITES.FTG");
    put(fixture.root / "not-an-asset");
    fs::create_symlink("../not-an-asset", root / "linked");
    fs::create_directory_symlink("..", root / "linked-dir");
    fs::path actual;
    auto descriptor = dk::portmaster::open_asset(root, ".\\$GaMe\\graphics/sprites.ftg", &actual);
    std::array<char, 7> bytes{};
    const auto read_result = read(descriptor, bytes.data(), bytes.size());
    close(descriptor);
    require(actual == "Dark/Graphics/SPRITES.FTG", "Incorrect on-disk spelling");
    require(read_result == 7 && std::string_view(bytes.data(), bytes.size()) == "fixture", "Incorrect asset read");
    rejects<std::invalid_argument>(root, "../not-an-asset", "component");
    rejects<std::invalid_argument>(root, "/etc/passwd", "relative");
    rejects<std::invalid_argument>(root, "C:\\unknown", "relative");
    rejects<std::invalid_argument>(root, "$UNKNOWN\\sprites.ftg", "macro");
    rejects<std::system_error>(root, "linked", "linked");
    rejects<std::system_error>(root, "linked-dir/not-an-asset", "linked-dir");
    rejects<std::system_error>(root, "$GAME/missing", "missing");
    put(root / "Dark/Graphics/sprites.ftg");
    rejects<std::runtime_error>(root, "$GAME/graphics/SPRITES.FTG", "Ambiguous");
}

void stock_cases(const fs::path& root) {
    constexpr std::string_view paths[] = {
        "$GAME\\PACKMAN.CFG", "$GAME\\PACKMNEX.CFG",
        "$GAME\\deftxtex\\GENERAL.TXT", "$GAME\\scenario\\fixed\\M01F\\m01f.scn",
        "$GAME\\scenario\\fixed\\FGX1\\fgx1.scn", "$GAME\\scenario\\multi\\2bah\\TACTICS.MM",
    };
    for (const auto name : paths) {
        fs::path actual;
        const int descriptor = dk::portmaster::open_asset(root, name, &actual);
        char byte{};
        const auto result = read(descriptor, &byte, 1);
        close(descriptor);
        require(result == 1, "Missing stock asset bytes");
        std::printf("%.*s -> %s\n", static_cast<int>(name.size()), name.data(), actual.c_str());
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 2) throw std::invalid_argument("usage: asset-path-probe [gamedata]");
        fixture_cases();
        if (argc == 2) stock_cases(argv[1]);
        std::puts("Stage-root confinement, case-fold lookup and ambiguity diagnostics: PASS");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
