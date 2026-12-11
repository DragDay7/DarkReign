#include "platform/dk_platform_posix.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

std::string ReadFile(const fs::path& path) {
    std::ifstream input(path);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

bool Check(bool condition, const char* message) {
    if (!condition) std::cerr << message << '\n';
    return condition;
}

bool TestPaths() {
    using dk::posix::ResolveAssetPath;
    fs::create_directories("gamedata/Dark/ScEnArIo");
    fs::create_directories("conf");
    std::ofstream("gamedata/Dark/ScEnArIo/Intro.MAP") << "map";
    std::ofstream("gamedata/TaCtIcS.CfG") << "stock tactics";
    std::ofstream("gamedata/Layout.cfg") << "stock layout";
    std::ofstream("gamedata/DkReIgN.ExE") << "fixture";
    std::ofstream("gamedata/Slot.SAV") << "asset-side file";
    std::ofstream("conf/tactics.cfg") << "user tactics";

    dk::posix::ConfigureRoots("gamedata", "conf", "save");
    if (!Check(dk::posix::SeedUserConfig(), "seed failed")) return false;
    bool ok = Check(ReadFile(ResolveAssetPath(".\\dark\\scenario\\intro.map", false)) == "map",
                    "backslash or mixed-case lookup failed");
    ok &= Check(ReadFile(ResolveAssetPath("gamedata/dkreign.exe", false)) == "fixture",
                "explicit gamedata path resolved incorrectly");
    ok &= Check(dk_find_files("dark/scenario", "*.MAP") == std::vector<std::string>{"Intro.MAP"},
                "case-insensitive enumeration failed");
    ok &= Check(ReadFile("conf/tactics.cfg") == "user tactics", "existing config overwritten");
    ok &= Check(ReadFile(ResolveAssetPath("TACTICS.CFG", false)) == "user tactics",
                "config override not selected");
    ok &= Check(ReadFile("conf/LAYOUT.CFG") == "stock layout", "missing config not seeded");
    ok &= Check(ResolveAssetPath("layout.cfg", true) == "conf/LAYOUT.CFG", "config write escaped conf");
    ok &= Check(!fs::exists(ResolveAssetPath("slot.sav", false)), "save read leaked into gamedata");
    ok &= Check(ResolveAssetPath("Slot.SAV", true) == "save/Slot.SAV", "save write escaped save");
    std::ofstream(ResolveAssetPath("Slot.SAV", true)) << "user save";
    ok &= Check(ReadFile(ResolveAssetPath("slot.sav", false)) == "user save", "write did not invalidate cache");
    ok &= Check(ResolveAssetPath("slot.prg", true) == "save/slot.prg", "progress write escaped save");
    ok &= Check(ResolveAssetPath("dark/scenario/intro.map", true).empty(), "gamedata write accepted");
    ok &= Check(ResolveAssetPath("../escape.cfg", true).empty(), "path traversal accepted");
    std::ofstream("gamedata/Dark/packman.cfg") << "[Setup]\nEnabled=1\n[Shell]\nPacks=shell.ftg\n";
    char sections[32]{};
    constexpr char expected[]{"Setup\0Shell\0"};
    ok &= Check(GetPrivateProfileStringA(nullptr, nullptr, "", sections, sizeof sections,
                                        "dark/packman.cfg") > 0 &&
                std::string_view(sections, sizeof expected) == std::string_view(expected, sizeof expected),
                "profile section enumeration is not double-NUL terminated");
    return ok;
}

bool TestCrashLog() {
    const pid_t child = fork();
    if (child < 0) return Check(false, "fork failed");
    if (child == 0) {
        const rlimit limit{0, 0};
        if (setrlimit(RLIMIT_CORE, &limit) != 0 || !dk::posix::InstallCrashHandler()) _exit(1);
        raise(SIGABRT);
        _exit(2);
    }
    int status = 0;
    if (!Check(waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT,
               "fatal handler did not re-raise SIGABRT with the default disposition")) return false;
    const auto log = ReadFile("exception.log");
    return Check(log.starts_with("Fatal signal " + std::to_string(SIGABRT) + " si_code=") &&
                     log.ends_with(" si_addr=0x0\n"),
                 "fatal handler did not log signal number, code, and address");
}

} // namespace

int main() {
    auto scratch = (fs::temp_directory_path() / "darkreign-posix-paths-XXXXXX").string();
    if (!mkdtemp(scratch.data())) return 1;
    const auto original = fs::current_path();
    fs::current_path(scratch);
    const bool paths_ok = TestPaths();
    const bool crash_ok = TestCrashLog();
    fs::current_path(original);
    fs::remove_all(scratch);
    return paths_ok && crash_ok ? 0 : 1;
}
