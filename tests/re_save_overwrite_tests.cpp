#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "save/save.h"
#include "core/tlog.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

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

std::string save_name(const fs::path& path, [[maybe_unused]] const fs::path& save_root) {
#ifdef _WIN32
    return path.string();
#else
    return path.lexically_relative(save_root).string();
#endif
}

std::string read_save(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool test_overwrite(const fs::path& directory, const fs::path& save_root) {
    const auto path = directory / "dark.sav";
    const auto filename = save_name(path, save_root);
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
#ifdef _WIN32
    const HANDLE locked = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (locked == INVALID_HANDLE_VALUE) return false;
    const bool refused = !write_progress();
    ::CloseHandle(locked);
    if (!refused || read_save(path) != first) return false;
#else
    // POSIX rename can replace an open file, but cannot replace a directory.
    const auto blocked = directory / "replace.sav";
    if (!fs::create_directory(blocked) ||
        dk::Save_WriteGame(save_name(blocked, save_root).c_str(), 1) ||
        !fs::remove(blocked) || read_save(path) != first) return false;
#endif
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
#ifdef _WIN32
    const fs::path save_root;
#else
    const auto save_root = root / "save";
    dk::posix::ConfigureRoots(".", ".", save_root.string().c_str());
#endif
    dk::logging_options.mask = 1;
    dk::logging_options.to_file = 1;
    std::snprintf(dk::logging_options.path, sizeof(dk::logging_options.path), "tactics.log");
    dk::tlog_init(argv[1]);
    const bool saved = test_overwrite(directory, save_root);
    const auto blocked = directory / "dark.sav" / "blocked.sav";
    const auto blocked_filename = save_name(blocked, save_root);
    const bool refused = saved && !dk::Save_WriteGame(blocked_filename.c_str(), 1);
    dk::tlog_done();
    const auto log = read_save(root / "tactics.log");
    const auto logged = [&](const std::string& message) {
        return log.find("Dark Reign save: " + message) != std::string::npos;
    };
#ifdef _WIN32
    const bool replacement_logged = logged("replace destination: Win32 error") &&
        logged("commit destination: " + (directory / "dark.sav").string());
#else
    const bool replacement_logged = logged("replace destination: errno") &&
        logged("commit destination: " + (directory / "replace.sav").string());
#endif
    const bool has_diagnostics = replacement_logged &&
        logged("destination has ") &&
        logged("create save directory: " + blocked.parent_path().string()) &&
        logged("open destination: " + blocked.string());
    fs::remove_all(root);
    if (!saved || !refused) std::cerr << "Atomic save creation, preservation, or replacement failed\n";
    if (!has_diagnostics) std::cerr << "Save failure details were missing from tactics.log\n";
    return saved && refused && has_diagnostics ? 0 : 1;
}
