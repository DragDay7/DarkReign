#pragma once

#include <span>
#include <string>
#include <string_view>

namespace dk::portmaster {
inline constexpr char user_profile_name[] = "conf/TACTICS.CFG";
struct ProfileUpdate { std::string_view section, key, value; };

void seed_user_profile();
std::string read_user_profile();
void write_user_profile(std::span<const ProfileUpdate> updates);
void ensure_save_directory();
} // namespace dk::portmaster
