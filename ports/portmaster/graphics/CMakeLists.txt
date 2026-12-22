cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(DarkReignPortMasterGraphics LANGUAGES CXX)
    include(CTest)
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "The PortMaster presenter probe targets Linux")
endif()

set(DARKREIGN_PRESENT_SDL_INCLUDE "" CACHE PATH "Optional SDL2 headers for a private cross build")
set(DARKREIGN_PRESENT_SDL_LIBRARY "" CACHE FILEPATH "Optional device SDL2 link fixture")
if(DARKREIGN_PRESENT_SDL_INCLUDE AND DARKREIGN_PRESENT_SDL_LIBRARY)
    add_library(darkreign_present_sdl SHARED IMPORTED)
    set_target_properties(darkreign_present_sdl PROPERTIES
        IMPORTED_LOCATION "${DARKREIGN_PRESENT_SDL_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${DARKREIGN_PRESENT_SDL_INCLUDE}")
    set(present_sdl darkreign_present_sdl)
elseif(DARKREIGN_PRESENT_SDL_INCLUDE OR DARKREIGN_PRESENT_SDL_LIBRARY)
    message(FATAL_ERROR "Set both SDL2 link fixture and include directory, or neither")
else()
    find_package(SDL2 CONFIG REQUIRED)
    set(present_sdl SDL2::SDL2)
endif()

set(engine_source "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/re")
add_library(darkreign-portmaster-sdl INTERFACE)
target_link_libraries(darkreign-portmaster-sdl INTERFACE "${present_sdl}")
add_library(darkreign-portmaster-video STATIC
    "${engine_source}/render/video.cpp"
    "${engine_source}/platform/video_gl.cpp"
    "${engine_source}/platform/video_gl_filters.cpp")
target_compile_features(darkreign-portmaster-video PUBLIC cxx_std_20)
target_include_directories(darkreign-portmaster-video PUBLIC "${engine_source}")
target_link_libraries(darkreign-portmaster-video PUBLIC darkreign-portmaster-sdl)

add_executable(darkreign-present-probe present_probe.cpp)
target_link_libraries(darkreign-present-probe PRIVATE darkreign-portmaster-video ${CMAKE_DL_LIBS})
set_target_properties(darkreign-present-probe PROPERTIES SKIP_BUILD_RPATH TRUE)

if(BUILD_TESTING)
    add_executable(darkreign-video-runtime-probe video_runtime_probe.cpp)
    target_link_libraries(darkreign-video-runtime-probe PRIVATE darkreign-portmaster-video)
    set_target_properties(darkreign-video-runtime-probe PROPERTIES SKIP_BUILD_RPATH TRUE)
    add_test(NAME darkreign-present-geometry COMMAND darkreign-present-probe --geometry-only)
    add_test(NAME darkreign-video-headless COMMAND darkreign-video-runtime-probe)
endif()
