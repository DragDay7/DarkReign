#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace dk::portmaster {

// An asset opens relative to the staged root and never traverses a symlink.
// On success the caller owns the returned read-only descriptor.
int open_asset(const std::filesystem::path& staged_root, std::string_view legacy_path,
               std::filesystem::path* actual_relative = nullptr);
std::vector<std::string> find_assets(const std::filesystem::path& staged_root, std::string_view directory,
                                     std::string_view pattern);
bool remove_save_entry(const std::filesystem::path& save_directory, std::string_view filename);

} // namespace dk::portmaster
