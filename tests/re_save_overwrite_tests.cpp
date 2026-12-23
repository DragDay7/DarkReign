#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "save/save.h"
#include "core/tlog.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace dk {
void standalone_startup_stage(const char*) {}
}

namespace {

namespace fs = std::filesystem;

std::string read_save(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool test_overwrite(const fs::path& directory) {
    const auto path = directory / "dark.sav";
    const auto filename = path.string();
    dk::shell_progress.progress_only = 1;
    const auto write_progress = [&] { return dk::Save_WriteGame(filename.c_str(), 1) != 0; };
    const auto only_save = [&] {
        auto entry = fs::directory_iterator(directory);
        return entry != fs::directory_iterator{} && entry->path() == path &&
               ++entry == fs::directory_iterator{};
    };
    if (fs::exists(directory) || !write_progress() || !only_save()) return false;
    const auto first = read_save(path);
    if (!first.starts_with("DRSV")) return false;

    dk::shell_progress.mission_unlocked = 2;
    const HANDLE locked = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (locked == INVALID_HANDLE_VALUE) return false;
    const bool refused = !write_progress();
    ::CloseHandle(locked);
    if (!refused || read_save(path) != first) return false;
    if (!only_save() || !write_progress()) return false;
    const auto updated = read_save(path);
    return updated.starts_with("DRSV") && updated != first && only_save();
}

} // namespace

int main(int argc, char** argv) {
    if (!LoadTestOriginalData(DARKREIGN_TEST_ORIGINAL_EXE)) return 1;
    if (argc != 2 || !fs::create_directory(argv[1])) return 1;
    const fs::path root = argv[1];
    const auto directory = root / "save" / "campaign";
    dk::logging_options.mask = 1;
    dk::logging_options.to_file = 1;
    std::snprintf(dk::logging_options.path, sizeof(dk::logging_options.path), "tactics.log");
    dk::tlog_init(argv[1]);
    const bool saved = test_overwrite(directory);
    const auto blocked = directory / "dark.sav" / "blocked.sav";
    const bool refused = saved && !dk::Save_WriteGame(blocked.string().c_str(), 1);
    dk::tlog_done();
    const auto log = read_save(root / "tactics.log");
    const auto logged = [&](const std::string& message) {
        return log.find("Dark Reign save: " + message) != std::string::npos;
    };
    const bool has_diagnostics = logged("replace destination: Win32 error") &&
        logged("commit destination: " + (directory / "dark.sav").string()) &&
        logged("destination has ") &&
        logged("create save directory: " + blocked.parent_path().string()) &&
        logged("open destination: " + blocked.string());
    fs::remove_all(root);
    if (!saved || !refused) std::cerr << "Atomic save creation, preservation, or replacement failed\n";
    if (!has_diagnostics) std::cerr << "Save failure details were missing from tactics.log\n";
    return saved && refused && has_diagnostics ? 0 : 1;
}
