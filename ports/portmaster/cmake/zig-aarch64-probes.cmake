# Diagnostic-only cross build when an Ubuntu aarch64 build root is unavailable.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES DARKREIGN_ZIG)

if(NOT EXISTS "${DARKREIGN_ZIG}")
    message(FATAL_ERROR "Set DARKREIGN_ZIG to the absolute path of Zig 0.15.2")
endif()

file(TO_CMAKE_PATH "${DARKREIGN_ZIG}" zig_executable)
set(CMAKE_C_COMPILER "${zig_executable};cc;-target;aarch64-linux-gnu.2.35")
set(CMAKE_CXX_COMPILER "${zig_executable};c++;-target;aarch64-linux-gnu.2.35")
set(CMAKE_AR "${zig_executable}")
set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> ar qc <TARGET> <OBJECTS>")
set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> ar qc <TARGET> <OBJECTS>")
set(CMAKE_C_ARCHIVE_FINISH "")
set(CMAKE_CXX_ARCHIVE_FINISH "")
