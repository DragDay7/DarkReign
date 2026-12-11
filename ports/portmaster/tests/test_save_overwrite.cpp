// Link this probe with the PortMaster game, rebuilding only igievnt.cpp
// with -DSave_WriteGame=Save_OverwriteProbe. Drive an in-match quick save
// in an isolated game directory to exercise the real save and restore stages.
#include "core/dk_globals.h"
#include "platform/dk_platform_posix.h"
#include "save/save.h"
#include "sim/weapon.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/resource.h>

namespace {

constexpr auto target = "save/dark.sav";

void check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "save overwrite regression: %s\n", message);
    std::exit(1);
}

int save_dark() {
    return dk::Save_WriteGame(target, 0);
}

std::string read_save(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void check_no_temporary(const std::filesystem::path& path) {
    for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
        check(!entry.path().filename().string().starts_with(".darkreign-save."),
              "temporary save was not cleaned up");
    }
}

void test_live_overwrite() {
    check(dk::map_width() > 0 && dk::map_height() > 0 && dk::teams()[0].unit_head,
          "quick save did not run in a live match");
    const std::filesystem::path path = dk::posix::ResolveAssetPath(target, true);
    check(!path.empty() && !std::filesystem::exists(path), "fixture needs a fresh isolated save directory");
    check(save_dark() == 1, "initial live save failed");
    const auto original = read_save(path);
    check(original.starts_with("DRSV") && original.size() > 4096, "initial save is not a DRSV body");

    auto& queue = dk::path_unit_queues()[0];
    const int count = queue.count;
    queue.count = -1;
    const int invalid_state = save_dark();
    queue.count = count;
    check(invalid_state == 0 && read_save(path) == original, "validation failure replaced the existing save");
    check_no_temporary(path);
    std::puts("save overwrite regression: invalid live search queue preserved the previous save");

    struct rlimit original_limit{};
    check(::getrlimit(RLIMIT_FSIZE, &original_limit) == 0 && original_limit.rlim_cur > 4096,
          "cannot read a usable file-size limit");
    auto limit = original_limit;
    limit.rlim_cur = 4096;
    const auto previous_handler = std::signal(SIGXFSZ, SIG_IGN);
    check(previous_handler != SIG_ERR && ::setrlimit(RLIMIT_FSIZE, &limit) == 0, "cannot inject a short file write");
    const int short_write = save_dark();
    check(::setrlimit(RLIMIT_FSIZE, &original_limit) == 0, "cannot restore file-size limit");
    std::signal(SIGXFSZ, previous_handler);
    check(short_write == 0 && read_save(path) == original, "short write replaced the existing save");
    check_no_temporary(path);
    std::puts("save overwrite regression: real short write preserved the previous save");

    dk::UNIT retired{};
    retired.id = -1;
    auto& projectiles = dk::projectile_head();
    auto* previous_head = projectiles;
    dk::PROJECTILE shot{};
    shot.id = -100;
    shot.type = dk::Weapon_DefaultType();
    shot.owner = {&retired, 456};
    shot.target.kind = 2;
    shot.target.unit = {&retired, 456};
    shot.next = previous_head;
    if (previous_head) previous_head->previous = &shot;
    projectiles = &shot;
    const int overwritten = save_dark();
    projectiles = previous_head;
    if (previous_head) previous_head->previous = nullptr;

    const auto updated = read_save(path);
    check(overwritten == 1 && updated.starts_with("DRSV") && updated != original,
          "live overwrite with a retired projectile target failed");
    check(shot.owner.pointer == &retired && shot.target.unit.pointer == &retired,
          "save mutated the live projectile handles");
    check_no_temporary(path);
    std::puts("save overwrite regression: live overwrite with retired projectile target passed");
}

} // namespace

namespace dk {

int Save_OverwriteProbe(const char* filename, int shell_only) {
    static bool ran = false;
    if (!ran && !shell_only) {
        ran = true;
        test_live_overwrite();
    }
    return Save_WriteGame(filename, shell_only);
}

} // namespace dk
