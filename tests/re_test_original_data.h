#pragma once

#include "core/dk_data.h"

#include <cstdio>
#include <string>

inline bool LoadTestOriginalData(const char* path) {
    std::string error;
    if (dk::original_data::LoadFromExecutable(path, error)) return true;
    std::fprintf(stderr, "%s\n", error.c_str());
    return false;
}
