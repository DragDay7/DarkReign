cmake_minimum_required(VERSION 3.24)
project(DarkReign VERSION 0.2.7 LANGUAGES C CXX)

option(DARKREIGN_PORTMASTER "Build Linux/PortMaster native target" OFF)

if(CMAKE_SIZEOF_VOID_P LESS 8)
    message(FATAL_ERROR "A native 64-bit toolchain is required.")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
if(NOT MSVC)
    message(FATAL_ERROR "The Windows build requires MSVC.")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Build SDL2 as a static library BEFORE applying project-wide /W4 /WX flags so
# third-party C sources compile cleanly with the same static MSVC CRT (/MT).
set(SDL2_SOURCE "${CMAKE_SOURCE_DIR}/artifacts/dependencies/SDL2")
if(NOT EXISTS "${SDL2_SOURCE}/CMakeLists.txt")
    message(FATAL_ERROR "Run python tools/project.py build (or setup) to acquire pinned SDL2 sources.")
endif()
set(SDL2_WINDOWS_VIDEO "${SDL2_SOURCE}/src/video/windows/SDL_windowsvideo.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SDL2_WINDOWS_VIDEO}")
file(STRINGS "${SDL2_WINDOWS_VIDEO}" SDL2_D3D_PATCH_MARKER
    REGEX "DarkReignRE: keep the adapter-query ABI without loading disabled renderers" LIMIT_COUNT 1)
if(NOT SDL2_D3D_PATCH_MARKER)
    message(FATAL_ERROR "Run python tools/project.py build (or setup) to patch the pinned SDL2 sources before configuring.")
endif()
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_SDL2MAIN ON CACHE BOOL "" FORCE)
set(SDL_AUDIO ON CACHE BOOL "" FORCE)
set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
set(SDL_POWER OFF CACHE BOOL "" FORCE)
set(SDL_FORCE_STATIC_VCRT ON CACHE BOOL "" FORCE)
set(SDL_OPENGL ON CACHE BOOL "" FORCE)
set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
set(SDL_RENDER_D3D OFF CACHE BOOL "" FORCE)
set(SDL_DIRECTX OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
add_subdirectory("${SDL2_SOURCE}" "${CMAKE_BINARY_DIR}/sdl2" EXCLUDE_FROM_ALL)

set(SDL2_MIXER_SOURCE "${CMAKE_SOURCE_DIR}/artifacts/dependencies/SDL2_mixer")
if(NOT EXISTS "${SDL2_MIXER_SOURCE}/CMakeLists.txt")
    message(FATAL_ERROR "Run python tools/project.py build to acquire pinned SDL2_mixer sources.")
endif()
set(BUILD_SHARED_LIBS OFF)
foreach(codec CMD FLAC GME MOD MP3 MIDI OPUS WAVPACK)
    set(SDL2MIXER_${codec} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL2MIXER_VORBIS STB CACHE STRING "" FORCE)
set(SDL2MIXER_WAVE ON CACHE BOOL "" FORCE)
set(SDL2MIXER_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_SAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${SDL2_MIXER_SOURCE}" "${CMAKE_BINARY_DIR}/sdl2_mixer" EXCLUDE_FROM_ALL)

elseif(UNIX)
    if(DARKREIGN_PORTMASTER)
        set(CMAKE_SKIP_RPATH ON)
    endif()

    set(DARKREIGN_SDL2_INCLUDE "" CACHE PATH "Target SDL2 header directory")
    set(DARKREIGN_SDL2_LIBRARY "" CACHE FILEPATH "Target SDL2 shared library")
    set(DARKREIGN_SDL2_MIXER_INCLUDE "" CACHE PATH "Target SDL2_mixer header directory")
    set(DARKREIGN_SDL2_MIXER_LIBRARY "" CACHE FILEPATH "Target SDL2_mixer shared library")
    if(DARKREIGN_SDL2_INCLUDE AND DARKREIGN_SDL2_LIBRARY)
        add_library(darkreign-sdl2 SHARED IMPORTED)
        set_target_properties(darkreign-sdl2 PROPERTIES
            IMPORTED_LOCATION "${DARKREIGN_SDL2_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${DARKREIGN_SDL2_INCLUDE}")
        set(portmaster_sdl2 darkreign-sdl2)
    elseif(CMAKE_CROSSCOMPILING OR DARKREIGN_SDL2_INCLUDE OR DARKREIGN_SDL2_LIBRARY)
        message(FATAL_ERROR "Provide both DARKREIGN_SDL2_INCLUDE and DARKREIGN_SDL2_LIBRARY.")
    else()
        find_package(SDL2 QUIET)
        if(TARGET SDL2::SDL2)
            set(portmaster_sdl2 SDL2::SDL2)
        else()
            find_package(PkgConfig REQUIRED)
            pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
            set(portmaster_sdl2 PkgConfig::SDL2)
        endif()
    endif()
    if(DARKREIGN_SDL2_MIXER_INCLUDE AND DARKREIGN_SDL2_MIXER_LIBRARY)
        add_library(darkreign-sdl2-mixer SHARED IMPORTED)
        set_target_properties(darkreign-sdl2-mixer PROPERTIES
            IMPORTED_LOCATION "${DARKREIGN_SDL2_MIXER_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${DARKREIGN_SDL2_MIXER_INCLUDE}")
        set(portmaster_sdl2_mixer darkreign-sdl2-mixer)
    elseif(CMAKE_CROSSCOMPILING OR DARKREIGN_SDL2_MIXER_INCLUDE OR DARKREIGN_SDL2_MIXER_LIBRARY)
        message(FATAL_ERROR "Provide both DARKREIGN_SDL2_MIXER_INCLUDE and DARKREIGN_SDL2_MIXER_LIBRARY.")
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SDL2_MIXER REQUIRED IMPORTED_TARGET SDL2_mixer)
        set(portmaster_sdl2_mixer PkgConfig::SDL2_MIXER)
    endif()
else()
    message(FATAL_ERROR "Use MSVC on Windows or build on Linux.")
endif()

set(LIBSMACKER_SOURCE "${CMAKE_SOURCE_DIR}/artifacts/dependencies/libsmacker")
if(NOT EXISTS "${LIBSMACKER_SOURCE}/smacker.c")
    message(FATAL_ERROR "Run python tools/project.py build to acquire and patch pinned libsmacker sources.")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LIBSMACKER_SOURCE}/smacker.c")
file(SHA256 "${LIBSMACKER_SOURCE}/smacker.c" LIBSMACKER_SHA256)
if(NOT LIBSMACKER_SHA256 STREQUAL "59c902282317f6e62bc76ab5fb24471c8509937584f0123fd55ecb5d991bb182")
    message(FATAL_ERROR "Run python tools/project.py build to patch pinned libsmacker sources.")
endif()
if(WIN32 OR NOT DARKREIGN_PORTMASTER)
    add_library(darkreign-libsmacker STATIC "${LIBSMACKER_SOURCE}/smacker.c")
else()
    add_library(darkreign-libsmacker SHARED "${LIBSMACKER_SOURCE}/smacker.c")
    set_target_properties(darkreign-libsmacker PROPERTIES OUTPUT_NAME smacker NO_SONAME OFF SOVERSION 1)
endif()
if(UNIX)
    target_compile_options(darkreign-libsmacker PUBLIC -fsigned-char)
endif()
target_include_directories(darkreign-libsmacker SYSTEM PUBLIC "${LIBSMACKER_SOURCE}")
if(WIN32)
    target_compile_definitions(darkreign-libsmacker PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

set(ANET_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/re/third_party/anet")
set(anet_includes h demo/utils src/tca src/3rdparty/d3des src/3rdparty/md5 src/score)
if(WIN32)
    list(APPEND anet_includes src/win/h src/win/stub)
    set(anet_driver_sources "${ANET_SOURCE}/src/win/winets/wstcp.c"
        "${ANET_SOURCE}/src/win/winets/wstcpdll.c")
    set(anet_lan_sources "${ANET_SOURCE}/src/win/winets/adialup.c")
    set(anet_platform_sources src/win/dp/enumapp.c src/win/dp/launchap.c)
    set(anet_type STATIC)
else()
    set(anet_driver_sources "${ANET_SOURCE}/src/linux/uudp/uudps.c")
    set(anet_platform_sources src/linux/dp/enumapp.c src/linux/dp/launchap.c)
    if(DARKREIGN_PORTMASTER)
        set(anet_type SHARED)
    else()
        set(anet_type STATIC)
    endif()
endif()
list(TRANSFORM anet_includes PREPEND "${ANET_SOURCE}/")
add_library(darkreign-anet-winets2 OBJECT ${anet_driver_sources})
target_compile_definitions(darkreign-anet-winets2 PRIVATE ANET_DRIVER_PREFIX=winets2_)
add_library(darkreign-anet-wudplan OBJECT ${anet_driver_sources} ${anet_lan_sources})
target_compile_definitions(darkreign-anet-wudplan PRIVATE ANET_DRIVER_PREFIX=wudplan_ TCP_LAN)

set(anet_sources
    src/dp/q.c src/dp/dpio.c src/dp/dprint.c src/dp/dynatab.c src/dp/ini.c src/dp/assoctab.c
    src/dp/delay.c src/dp/dp2.c src/dp/dptab.c src/dp/hkeytab.c src/dp/enumsrv2.c src/dp/dpprivy.c
    src/dp/dpexcept.c src/dp/dpscore.c src/dp/deltas.c src/dp/ptimer.c src/dp/dpuser.c
    src/dp/dpshutdn.c src/dp/launchparams.c src/dp/dictset.c
    src/tca/tca.c src/tca/tcapw.c src/tca/tserv.c src/tca/tserva.c src/tca/crypttab.c
    src/score/scorerep.c src/3rdparty/d3des/d3des.c src/3rdparty/md5/md5c.c
    demo/utils/mywcs.c demo/utils/eclock.c demo/utils/dpcrc32.c demo/utils/logpkt.c
    ${anet_platform_sources})
list(TRANSFORM anet_sources PREPEND "${ANET_SOURCE}/")
add_library(darkreign-anet ${anet_type} ${anet_sources} src/re/net/anet_static_drivers.c
    $<TARGET_OBJECTS:darkreign-anet-winets2> $<TARGET_OBJECTS:darkreign-anet-wudplan>)
foreach(target darkreign-anet darkreign-anet-winets2 darkreign-anet-wudplan)
    target_include_directories(${target} SYSTEM PRIVATE ${anet_includes})
    target_compile_definitions(${target} PRIVATE ANET_NO_AEH COMM_INST dp_ANET2 DYNALINK=1)
    if(WIN32)
        target_compile_definitions(${target} PRIVATE ANET_STATIC WIN32 _WINDOWS
            NO_DLLMAIN WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
        target_compile_options(${target} PRIVATE /W2)
    else()
        target_compile_definitions(${target} PRIVATE UNIX LINUX _GNU_SOURCE ANET_PREFIXED_UDP
            stricmp=strcasecmp strnicmp=strncasecmp)
        target_compile_options(${target} PRIVATE -fsigned-char -fPIC)
    endif()
endforeach()
target_include_directories(darkreign-anet SYSTEM INTERFACE "${ANET_SOURCE}/h")
if(WIN32)
target_link_libraries(darkreign-anet PUBLIC ws2_32 winmm)
elseif(DARKREIGN_PORTMASTER)
    set_target_properties(darkreign-anet PROPERTIES OUTPUT_NAME anet NO_SONAME OFF SOVERSION 1
        SKIP_BUILD_RPATH ON)
    target_link_options(darkreign-anet PRIVATE -Wl,--no-undefined)
endif()

add_executable(anet_lan_probe EXCLUDE_FROM_ALL
    ports/portmaster/tests/anet_lan_probe.cpp src/re/core/dk_imports.cpp)
target_include_directories(anet_lan_probe PRIVATE src/re)
target_link_libraries(anet_lan_probe PRIVATE darkreign-anet)
if(WIN32)
    target_compile_definitions(anet_lan_probe PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

if(WIN32)
add_compile_options(/W4 /WX /Z7 $<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
if(CMAKE_GENERATOR MATCHES "Visual Studio")
    # Compile multiple translation units in parallel within each MSBuild project.
    add_compile_options(/MP)
endif()

# --- Core dependencies ---

find_package(OpenGL REQUIRED)

else()
    add_compile_options(-Wall -Wextra -Werror -Wno-unknown-pragmas)
    set(darkreign_platform_sources src/re/platform/dk_platform_posix.cpp)
    if(DARKREIGN_PORTMASTER)
        list(APPEND darkreign_platform_sources src/re/platform/handheld_input.cpp)
    endif()
endif()
set(darkreign_data_sources src/re/core/dk_data_runtime.cpp src/re/core/dk_pe32_loader.cpp)

set(DARKREIGN_NATIVE_SOURCES
    platform/dk_platform.cpp core/random.cpp core/crc32.cpp core/id.cpp core/geom.cpp core/sortlist.cpp core/priqueue.cpp core/linklist.cpp
    core/genllist.cpp core/nrutil.cpp core/line.cpp core/ll.cpp core/slist.cpp core/expressn.cpp core/timer.cpp io/cfile.cpp io/pack.cpp
    core/str.cpp core/mlstring.cpp io/packman.cpp core/utils.cpp io/textfile.cpp io/tftact.cpp io/tfparse.cpp io/parse_it.cpp
    world/path.cpp world/pathsrch.cpp world/pathsrch_astar.cpp world/pathsrch_move.cpp world/pathsrch_process.cpp
    world/pathsrch_queue.cpp world/pathsrch_trace.cpp world/pathsrch_unit.cpp world/map.cpp world/mapgrid.cpp world/terrain.cpp
    world/tile.cpp world/seemap.cpp world/stratmap.cpp world/fog.cpp world/grassfire.cpp world/cre.cpp world/blobs.cpp render/effects.cpp
    audio/syncstr.cpp world/region.cpp render/pixmap.cpp render/pcx.cpp render/backbuf.cpp render/display.cpp render/bmp.cpp render/palstuff.cpp
    render/video.cpp platform/video_blit.cpp platform/video_gl.cpp platform/video_gl_filters.cpp render/graph.cpp render/graph_blit.cpp render/blend.cpp render/sprite.cpp render/anim.cpp render/cursor.cpp
    render/font.cpp render/sortdisp.cpp render/ovl.cpp render/enhanced_visuals.cpp render/enhanced_hud.cpp
    audio/sound.cpp platform/audio_backend.cpp audio/gamemsg.cpp audio/codemsg.cpp platform/mouse.cpp platform/input.cpp
    platform/dierrno.cpp platform/dderrno.cpp platform/key.cpp platform/sdl_input.cpp sim/event.cpp sim/schedule.cpp sim/team.cpp sim/mp_teams.cpp sim/squad.cpp
    sim/damage.cpp sim/weapon.cpp sim/target.cpp render/expl.cpp render/hlthexpl.cpp render/swave.cpp render/vortex.cpp render/blip.cpp
    render/trail.cpp render/phaseeff.cpp render/plasma.cpp sim/unitid.cpp sim/partid.cpp sim/buildid.cpp sim/unitlist.cpp
    sim/iterate.cpp sim/unitinit.cpp sim/parts.cpp sim/unitproc.cpp sim/unitmisc.cpp sim/unitmove.cpp sim/unitact.cpp
    sim/prereq.cpp sim/ap.cpp sim/orders.cpp sim/build.cpp sim/endcond.cpp io/tfgen.cpp io/tfunit.cpp io/tfbuild.cpp
    io/tfweapon.cpp io/tfovl.cpp io/tfscen.cpp io/tfendcnd.cpp ai/ai.cpp ai/aip.cpp ai/ai_match.cpp ai/ai_parts.cpp
    ai/ai_debug.cpp ai/ai_team.cpp ai/aibuild.cpp save/save.cpp save/save_archive.cpp save/saveblk.cpp save/saveptr.cpp save/saveget.cpp
    ui/igiinit.cpp ui/igizone.cpp ui/igidisp.cpp ui/igievnt.cpp ui/briefing.cpp ui/edit.cpp ui/shell_chunks.cpp
    ui/shell_cdrom.cpp ui/shell_redsmk.cpp platform/movie_backend.cpp ui/shell_redwin.cpp ui/shell.cpp ui/shell_settings.cpp core/tactics.cpp core/debug.cpp core/error.cpp
    core/tlog.cpp core/deb_cons.cpp core/getargs.cpp)
list(TRANSFORM DARKREIGN_NATIVE_SOURCES PREPEND "src/re/")
if(WIN32)
set_source_files_properties(src/re/core/expressn.cpp src/re/io/parse_it.cpp src/re/world/pathsrch.cpp src/re/world/pathsrch_astar.cpp src/re/core/sortlist.cpp src/re/world/terrain.cpp src/re/render/palstuff.cpp src/re/sim/schedule.cpp
    src/re/ai/aibuild.cpp src/re/core/geom.cpp src/re/sim/weapon.cpp src/re/render/swave.cpp src/re/render/vortex.cpp
    src/re/third_party/openlibm/sim_math.cpp
    PROPERTIES COMPILE_OPTIONS "/fp:strict")
set_source_files_properties(src/re/render/phaseeff.cpp src/re/render/plasma.cpp
    PROPERTIES COMPILE_OPTIONS "/fp:fast;/Oi")
set_source_files_properties(src/re/sim/unitproc.cpp src/re/sim/unitmove.cpp src/re/sim/unitact.cpp
    PROPERTIES COMPILE_OPTIONS "/fp:strict")
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(settings_art_generator "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_settings_art.py")
set(settings_art_asset "${CMAKE_CURRENT_SOURCE_DIR}/src/re/ui/shell_settings_art.bin")
set(settings_art_include "${CMAKE_CURRENT_BINARY_DIR}/settings-art/shell_settings_art.inc")
add_custom_command(OUTPUT "${settings_art_include}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/settings-art"
    COMMAND "${Python3_EXECUTABLE}" -B "${settings_art_generator}" --embed "${settings_art_asset}" "${settings_art_include}"
    DEPENDS "${settings_art_generator}" "${settings_art_asset}"
    VERBATIM)
find_package(Threads REQUIRED)
set(darkreign_runtime_include "${CMAKE_CURRENT_BINARY_DIR}/runtime-data")
set(darkreign_runtime_generator "${CMAKE_CURRENT_SOURCE_DIR}/ports/portmaster/cmake/generate_runtime_data.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${darkreign_runtime_generator}" tools/research/extract_dk_data.py src/re/core/dk_data.h)
execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${darkreign_runtime_generator}"
    "${darkreign_runtime_include}" COMMAND_ERROR_IS_FATAL ANY)
set(ZLIB_104_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/re/third_party/zlib-1.0.4")
set(ZLIB_104_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/zlib104")
set(zlib_sources adler32.c compress.c deflate.c infblock.c infcodes.c inffast.c
    inflate.c inftrees.c infutil.c trees.c uncompr.c zutil.c)
set(zlib_inputs ${zlib_sources} infutil.h)
set(zlib_outputs ${zlib_sources} infutil.h)
list(TRANSFORM zlib_inputs PREPEND "${ZLIB_104_DIR}/")
list(TRANSFORM zlib_outputs PREPEND "${ZLIB_104_BUILD_DIR}/")
list(TRANSFORM zlib_sources PREPEND "${ZLIB_104_BUILD_DIR}/")
set(prepare_zlib "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare_zlib104.py")
add_custom_command(OUTPUT ${zlib_outputs}
    COMMAND "${Python3_EXECUTABLE}" -B "${prepare_zlib}" "${ZLIB_104_DIR}" "${ZLIB_104_BUILD_DIR}"
    DEPENDS "${prepare_zlib}" ${zlib_inputs}
    COMMENT "Preparing zlib 1.0.4 build sources"
    VERBATIM)
add_library(darkreign-zlib104 STATIC ${zlib_sources})
target_include_directories(darkreign-zlib104 PRIVATE "${ZLIB_104_DIR}")
target_compile_definitions(darkreign-zlib104 PRIVATE Z_PREFIX)
if(UNIX AND NOT DARKREIGN_PORTMASTER)
    target_compile_options(darkreign-zlib104 PRIVATE
        -Wno-error=implicit-fallthrough -Wno-error=sign-compare)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set_source_files_properties(src/re/core/deb_cons.cpp src/re/menus/mm_asvr.cpp src/re/menus/mm_instant_entry.cpp src/re/net/net_session.cpp
            PROPERTIES COMPILE_OPTIONS -Wno-error=stringop-truncation)
        set_source_files_properties(src/re/core/tlog.cpp PROPERTIES COMPILE_OPTIONS -Wno-error=format-truncation)
        set_source_files_properties(src/re/platform/movie_backend.cpp src/re/save/save.cpp
            PROPERTIES COMPILE_OPTIONS -Wno-error=ignored-attributes)
    endif()
endif()

set(mp_table_directory "${CMAKE_CURRENT_BINARY_DIR}/mp-data")
set(mp_table_inventory "${mp_table_directory}/mp_tables.inc")
set(mp_table_generator "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate_mp_tables.py")
add_custom_command(OUTPUT "${mp_table_inventory}"
    COMMAND "${Python3_EXECUTABLE}" -B "${mp_table_generator}" "${mp_table_inventory}"
    DEPENDS "${mp_table_generator}" tools/research/extract_dk_data.py src/re/core/dk_data.h
    COMMENT "Generating multiplayer table inventory"
    VERBATIM)

add_library(darkreign-engine OBJECT
    ${DARKREIGN_NATIVE_SOURCES} ${darkreign_platform_sources} ${darkreign_data_sources} src/re/core/dk_imports.cpp
    src/re/sim/world_sync.cpp
    src/re/third_party/openlibm/sim_math.cpp
    src/re/net/net_compat.cpp "${mp_table_inventory}" "${settings_art_include}"
    src/re/net/loading_poll.cpp
    src/re/editor/me_font.cpp
    src/re/core/activlink_list.cpp src/re/net/net.cpp src/re/net/net_round.cpp src/re/net/net_server.cpp
    src/re/net/net_session.cpp src/re/net/net_slot.cpp src/re/net/net_trans.cpp src/re/net/net_update.cpp
    src/re/net/net_zlib.cpp)
target_include_directories(darkreign-engine PUBLIC src/re "${darkreign_runtime_include}")
target_compile_definitions(darkreign-engine PUBLIC SDL_MAIN_HANDLED)
target_include_directories(darkreign-engine PRIVATE "${mp_table_directory}")
set_source_files_properties(src/re/ui/shell_settings.cpp
    PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/settings-art")
if(UNIX AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    target_compile_options(darkreign-engine PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-ffp-contract=off;-fsigned-char>)
endif()
if(WIN32)
# Keep the legacy CRT copy/format contracts in the two pinned protocol translations.
set_source_files_properties(src/re/net/net_session.cpp src/re/net/net_trans.cpp
    PROPERTIES COMPILE_DEFINITIONS _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(darkreign-engine PUBLIC
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(darkreign-engine PUBLIC
    Threads::Threads
    darkreign-zlib104 SDL2::SDL2-static SDL2_mixer::SDL2_mixer-static darkreign-libsmacker OpenGL::GL
    darkreign-anet ws2_32 winmm user32 gdi32 shell32 dbghelp)

enable_language(RC)
add_executable(darkreign WIN32
    src/re/core/dk_standalone_main.cpp
    src/re/core/dk_standalone.rc)
# Match the pinned PE's stack reserve and commit. Net_trans alone uses 1 MB.
target_link_options(darkreign PRIVATE /STACK:4000000,4000000 /DEBUG /OPT:REF /OPT:ICF)
target_link_libraries(darkreign PRIVATE darkreign-engine)
set_target_properties(darkreign PROPERTIES OUTPUT_NAME dkreign-re)
set(darkreign_executable darkreign)
else()
    target_link_libraries(darkreign-engine PUBLIC
        darkreign-zlib104 ${portmaster_sdl2} ${portmaster_sdl2_mixer} darkreign-libsmacker darkreign-anet)
    if(DARKREIGN_PORTMASTER)
        target_compile_definitions(darkreign-engine PUBLIC DARKREIGN_PORTMASTER=1)
        add_executable(darkreign-portmaster src/re/core/dk_standalone_main.cpp)
        target_link_libraries(darkreign-portmaster PRIVATE darkreign-engine)
        set_target_properties(darkreign-portmaster PROPERTIES OUTPUT_NAME darkreign.aarch64)
        set(darkreign_executable darkreign-portmaster)
    else()
        add_executable(darkreign src/re/core/dk_standalone_main.cpp)
        target_link_libraries(darkreign PRIVATE darkreign-engine)
        set_target_properties(darkreign PROPERTIES OUTPUT_NAME dkreign-re)
        set(darkreign_executable darkreign)
    endif()
endif()

# The reconstructed MultiMenu is linked only into the standalone target.
add_library(darkreign-instant-objects OBJECT
    src/re/menus/mm_anet.cpp
    src/re/menus/mm_asvr.cpp
    src/re/menus/mm_chat.cpp
    src/re/menus/mm_inet.cpp
    src/re/menus/mm_instant_button.cpp
    src/re/menus/mm_instant_chat_controls.cpp
    src/re/menus/mm_instant_chat_start.cpp
    src/re/menus/mm_instant_config.cpp
    src/re/menus/mm_instant_desktop.cpp
    src/re/menus/mm_instant_desktop_live.cpp
    src/re/menus/mm_instant_dropdown.cpp
    src/re/menus/mm_instant_edit.cpp
    src/re/menus/mm_instant_entry.cpp
    src/re/menus/mm_instant_lan.cpp
    src/re/menus/mm_instant_io.cpp
    src/re/menus/mm_instant_layers.cpp
    src/re/menus/mm_instant_main_page.cpp
    src/re/menus/mm_instant_map_popup.cpp
    src/re/menus/mm_instant_maps.cpp
    src/re/menus/mm_instant_match.cpp
    src/re/menus/mm_instant_minimap.cpp
    src/re/menus/mm_instant_play_ui.cpp
    src/re/menus/mm_instant_poll.cpp
    src/re/menus/mm_instant_rules.cpp
    src/re/menus/mm_instant_scenario.cpp
    src/re/menus/mm_instant_scrollbox.cpp
    src/re/menus/mm_instant_scrolltext.cpp
    src/re/menus/mm_instant_shared_pages.cpp
    src/re/menus/mm_instant_slider.cpp
    src/re/menus/mm_instant_ui.cpp
    src/re/menus/mm_mouse.cpp)
target_include_directories(darkreign-instant-objects PRIVATE src/re "${darkreign_runtime_include}")
if(WIN32)
    target_compile_definitions(darkreign-instant-objects PRIVATE
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(darkreign-instant-objects PRIVATE SDL2::SDL2-static)
else()
    if(DARKREIGN_PORTMASTER)
        target_compile_definitions(darkreign-instant-objects PRIVATE DARKREIGN_PORTMASTER=1)
    endif()
    target_link_libraries(darkreign-instant-objects PRIVATE ${portmaster_sdl2})
endif()
target_link_libraries(${darkreign_executable} PRIVATE darkreign-instant-objects)

add_library(darkreign-editor-objects OBJECT
    src/re/editor/me.cpp src/re/editor/me_bigmap.cpp src/re/editor/me_brush.cpp src/re/editor/me_brush_build.cpp
    src/re/editor/me_brush_object.cpp src/re/editor/me_brush_ovl.cpp src/re/editor/me_brush_path.cpp
    src/re/editor/me_brush_region.cpp src/re/editor/me_brush_start.cpp src/re/editor/me_brush_terrain.cpp
    src/re/editor/me_brush_unit.cpp src/re/editor/me_controls.cpp src/re/editor/me_desktop.cpp
    src/re/editor/me_edit.cpp src/re/editor/me_endcond.cpp src/re/editor/me_orders.cpp src/re/editor/me_path.cpp
    src/re/editor/me_main.cpp src/re/editor/me_menu.cpp src/re/editor/me_menu_file.cpp src/re/editor/me_minimap.cpp
    src/re/editor/me_player.cpp src/re/editor/me_stats.cpp src/re/editor/me_terrain.cpp src/re/editor/me_toggle_button.cpp)
target_include_directories(darkreign-editor-objects PRIVATE src/re "${darkreign_runtime_include}")
if(WIN32)
    target_compile_definitions(darkreign-editor-objects PRIVATE
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
else()
    if(DARKREIGN_PORTMASTER)
        target_compile_definitions(darkreign-editor-objects PRIVATE DARKREIGN_PORTMASTER=1)
    endif()
endif()
target_link_libraries(${darkreign_executable} PRIVATE darkreign-editor-objects)

enable_testing()
if(NOT DARKREIGN_PORTMASTER)
    add_executable(re-overlay-animation-tests tests/re_overlay_animation_tests.cpp)
    target_include_directories(re-overlay-animation-tests PRIVATE src/re)
    add_test(NAME re-overlay-animation-tests COMMAND re-overlay-animation-tests)

    if(WIN32)
        set(campaign_test_exe "${CMAKE_SOURCE_DIR}/runtime/future-of-war/dkreign.exe")
    else()
        set(campaign_test_exe "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    endif()
    add_executable(re-campaign-progress-tests tests/re_campaign_progress_tests.cpp)
    target_link_libraries(re-campaign-progress-tests PRIVATE darkreign-engine darkreign-instant-objects
        darkreign-editor-objects)
    add_test(NAME re-campaign-progress-tests COMMAND re-campaign-progress-tests "${campaign_test_exe}"
        "${CMAKE_CURRENT_BINARY_DIR}/re-campaign-progress-scratch")

    add_executable(re-shell-settings-tests tests/re_shell_settings_tests.cpp)
    target_link_libraries(re-shell-settings-tests PRIVATE darkreign-engine darkreign-instant-objects
        darkreign-editor-objects)
    add_test(NAME re-shell-settings-tests COMMAND re-shell-settings-tests "${campaign_test_exe}"
        "${CMAKE_CURRENT_BINARY_DIR}/re-shell-settings-scratch")

    add_executable(re-enhanced-visuals-tests tests/re_enhanced_visuals_tests.cpp)
    target_link_libraries(re-enhanced-visuals-tests PRIVATE darkreign-engine darkreign-instant-objects
        darkreign-editor-objects)
    add_test(NAME re-enhanced-visuals-tests COMMAND re-enhanced-visuals-tests "${campaign_test_exe}")
endif()

add_executable(re-mp-tests tests/re_mp_tests.cpp tests/mp/recovery_cases.cpp tests/mp/loading_cases.cpp)
target_link_libraries(re-mp-tests PRIVATE darkreign-engine darkreign-instant-objects
    darkreign-editor-objects)
add_test(NAME re-mp-codec COMMAND re-mp-tests codec)
add_test(NAME re-mp-world COMMAND re-mp-tests world)
add_test(NAME re-mp-window COMMAND re-mp-tests window)
add_test(NAME re-mp-fp COMMAND re-mp-tests fp)
add_test(NAME re-mp-ai COMMAND re-mp-tests ai)
add_test(NAME re-mp-math COMMAND re-mp-tests math)
if(WIN32)
    set(game_runtime "${CMAKE_SOURCE_DIR}/runtime/future-of-war")
    set(test_original_exe "${game_runtime}/dkreign.exe")
    foreach(mode IN ITEMS trajectories tables lobby wire sync recovery takeover events loading)
        add_test(NAME re-mp-${mode} COMMAND re-mp-tests ${mode} "${test_original_exe}")
    endforeach()
else()
    add_test(NAME re-mp-trajectories COMMAND re-mp-tests trajectories "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-tables COMMAND re-mp-tests tables "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-lobby COMMAND re-mp-tests lobby "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-wire COMMAND re-mp-tests wire "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-sync COMMAND re-mp-tests sync "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-recovery COMMAND re-mp-tests recovery "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-takeover COMMAND re-mp-tests takeover "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-events COMMAND re-mp-tests events "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    add_test(NAME re-mp-loading COMMAND re-mp-tests loading "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
endif()
if(MSVC)
    target_compile_options(re-mp-tests PRIVATE /fp:strict)
elseif(UNIX AND CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    target_compile_options(re-mp-tests PRIVATE -ffp-contract=off -fsigned-char)
endif()

if(UNIX AND DARKREIGN_PORTMASTER)
    add_executable(test_handheld_input_and_focus ports/portmaster/tests/test_handheld_input_and_focus.cpp)
    target_link_libraries(test_handheld_input_and_focus PRIVATE darkreign-engine
        darkreign-instant-objects darkreign-editor-objects)
    add_test(NAME test_handheld_input_and_focus COMMAND test_handheld_input_and_focus)
    add_test(NAME portmaster-touch-release COMMAND test_handheld_input_and_focus --touch)
    foreach(probe IN ITEMS test_main_menu_limit test_handheld_options_live)
        add_executable(${probe} ports/portmaster/tests/${probe}.cpp)
        target_link_libraries(${probe} PRIVATE darkreign-engine
            darkreign-instant-objects darkreign-editor-objects)
    endforeach()
endif()

if(UNIX AND NOT DARKREIGN_PORTMASTER)
    add_executable(re-posix-path-tests tests/re_posix_path_tests.cpp src/re/platform/dk_platform_posix.cpp)
    target_include_directories(re-posix-path-tests PRIVATE src/re)
    add_test(NAME re-posix-path-tests COMMAND re-posix-path-tests)

    add_executable(re-gles-indexed-tests tests/re_gles_indexed_tests.cpp)
    target_link_libraries(re-gles-indexed-tests PRIVATE darkreign-engine darkreign-instant-objects
        darkreign-editor-objects ${CMAKE_DL_LIBS})
    add_test(NAME re-gles-indexed-tests COMMAND re-gles-indexed-tests
        "${CMAKE_CURRENT_BINARY_DIR}/gamedata/dkreign.exe")
    set_tests_properties(re-gles-indexed-tests PROPERTIES ENVIRONMENT
        "SDL_VIDEODRIVER=offscreen;LIBGL_ALWAYS_SOFTWARE=1;MESA_GLES_VERSION_OVERRIDE=2.0")

    add_executable(re-linux-ctrl-resize-tests tests/re_linux_ctrl_resize_tests.cpp)
    target_link_libraries(re-linux-ctrl-resize-tests PRIVATE darkreign-engine darkreign-instant-objects
        darkreign-editor-objects)
    add_test(NAME re-linux-ctrl-resize-tests COMMAND re-linux-ctrl-resize-tests "${campaign_test_exe}")
    set_tests_properties(re-linux-ctrl-resize-tests PROPERTIES ENVIRONMENT
        "SDL_VIDEODRIVER=offscreen;LIBGL_ALWAYS_SOFTWARE=1;MESA_GLES_VERSION_OVERRIDE=2.0")
endif()

if(NOT DARKREIGN_PORTMASTER)
    foreach(test IN ITEMS re-save-roundtrip-tests re-save-overwrite-tests)
        string(REPLACE "-" "_" test_source "${test}")
        add_executable(${test} "tests/${test_source}.cpp")
        target_link_libraries(${test} PRIVATE darkreign-engine darkreign-instant-objects
            darkreign-editor-objects)
        target_compile_definitions(${test} PRIVATE DARKREIGN_TEST_ORIGINAL_EXE="${campaign_test_exe}")
    endforeach()
    add_test(NAME re-save-roundtrip-tests COMMAND re-save-roundtrip-tests)
    add_test(NAME re-save-overwrite-tests COMMAND re-save-overwrite-tests
        "${CMAKE_CURRENT_BINARY_DIR}/re-save-overwrite-scratch")
endif()

if(WIN32)
add_executable(re-net-tests tests/re_net_tests.cpp)
target_link_libraries(re-net-tests PRIVATE darkreign-engine darkreign-instant-objects
    darkreign-editor-objects)

add_executable(re-editor-tests
    tests/re_editor_tests.cpp src/re/editor/me_main.cpp src/re/editor/me_font.cpp
    ${darkreign_data_sources} src/re/platform/dk_platform.cpp)
target_include_directories(re-editor-tests PRIVATE src/re)
target_link_libraries(re-editor-tests PRIVATE winmm)
add_executable(re-editor-map-fixture tests/re_editor_map_fixture.cpp)
target_link_libraries(re-editor-map-fixture PRIVATE darkreign-engine darkreign-instant-objects
    darkreign-editor-objects)

add_executable(re-instant-desktop-tests
    tests/re_instant_desktop_tests.cpp src/re/menus/mm_instant_button.cpp src/re/menus/mm_instant_config.cpp
    src/re/menus/mm_instant_desktop.cpp src/re/menus/mm_instant_dropdown.cpp
    src/re/menus/mm_instant_layers.cpp src/re/menus/mm_instant_map_popup.cpp src/re/menus/mm_instant_maps.cpp src/re/menus/mm_instant_match.cpp
    src/re/menus/mm_instant_poll.cpp src/re/menus/mm_instant_rules.cpp src/re/menus/mm_instant_scenario.cpp
    src/re/menus/mm_instant_scrollbox.cpp src/re/menus/mm_instant_scrolltext.cpp src/re/menus/mm_instant_slider.cpp
    src/re/menus/mm_instant_ui.cpp ${darkreign_data_sources} src/re/platform/dk_platform.cpp src/re/core/str.cpp)
target_include_directories(re-instant-desktop-tests PRIVATE src/re)
target_link_libraries(re-instant-desktop-tests PRIVATE winmm SDL2::SDL2-static)
target_compile_definitions(re-instant-desktop-tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(re-layout-tests tests/re_layout_tests.cpp)
target_link_libraries(re-layout-tests PRIVATE darkreign-engine darkreign-instant-objects
    darkreign-editor-objects)

add_executable(re-gl-present-tests tests/re_gl_present_tests.cpp)
target_link_libraries(re-gl-present-tests PRIVATE darkreign-engine darkreign-instant-objects
    darkreign-editor-objects)

add_executable(re-dynamic-viewport-tests tests/re_dynamic_viewport_tests.cpp)
target_link_libraries(re-dynamic-viewport-tests PRIVATE darkreign-engine darkreign-instant-objects
    darkreign-editor-objects)

add_executable(re-standalone-data-tests
    tests/re_standalone_data_tests.cpp ${darkreign_data_sources} src/re/core/dk_imports.cpp src/re/platform/dk_platform.cpp
    src/re/core/debug.cpp src/re/core/genllist.cpp)
target_include_directories(re-standalone-data-tests PRIVATE src/re)
target_link_libraries(re-standalone-data-tests PRIVATE darkreign-anet ws2_32 winmm dbghelp)

foreach(test IN ITEMS re-editor-tests re-instant-desktop-tests re-standalone-data-tests)
    target_include_directories(${test} PRIVATE "${darkreign_runtime_include}")
    target_compile_definitions(${test} PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endforeach()
foreach(test IN ITEMS re-editor-tests re-instant-desktop-tests re-standalone-data-tests re-layout-tests
    re-gl-present-tests re-dynamic-viewport-tests)
    target_compile_definitions(${test} PRIVATE DARKREIGN_TEST_ORIGINAL_EXE="${test_original_exe}")
endforeach()

get_property(project_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(target IN LISTS project_targets)
    get_target_property(kind ${target} TYPE)
    if(kind MATCHES "^(EXECUTABLE|STATIC_LIBRARY|OBJECT_LIBRARY)$")
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/permissive->)
        if(NOT target STREQUAL "darkreign-zlib104")
            # Preserve the reconstructed callers' existing CRT buffer and stream contracts.
            target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
    endif()
endforeach()

add_test(NAME re-dynamic-viewport-tests COMMAND re-dynamic-viewport-tests)
foreach(test IN ITEMS re-layout-tests re-gl-present-tests re-standalone-data-tests re-instant-desktop-tests re-editor-tests)
    add_test(NAME ${test} COMMAND ${test})
endforeach()
# The desktop fixture opens the shipped preview via a repository-relative path.
set_tests_properties(re-instant-desktop-tests PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
add_test(NAME re-net-tests COMMAND re-net-tests "${CMAKE_CURRENT_BINARY_DIR}/re-net-scratch" "${game_runtime}")
add_test(NAME re-editor-map-fixture COMMAND re-editor-map-fixture
    "${game_runtime}" "${CMAKE_CURRENT_BINARY_DIR}/re-editor-map-scratch")
endif()

if(NOT DARKREIGN_PORTMASTER)
    if(WIN32)
        set(audio_test_assets "${game_runtime}")
        set(audio_test_libs SDL2::SDL2-static SDL2_mixer::SDL2_mixer-static)
    else()
        set(audio_test_assets "${CMAKE_CURRENT_BINARY_DIR}/gamedata")
        set(audio_test_libs ${portmaster_sdl2} ${portmaster_sdl2_mixer})
    endif()
    add_executable(re-audio-music-tests tests/re_audio_music_tests.cpp src/re/platform/audio_backend.cpp)
    target_include_directories(re-audio-music-tests PRIVATE src/re)
    target_compile_definitions(re-audio-music-tests PRIVATE SDL_MAIN_HANDLED)
    target_link_libraries(re-audio-music-tests PRIVATE ${audio_test_libs} Threads::Threads)
    add_test(NAME re-audio-music-tests COMMAND re-audio-music-tests
        "${audio_test_assets}" "${CMAKE_CURRENT_BINARY_DIR}/re-audio-music-scratch")
    set_tests_properties(re-audio-music-tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 15)

    add_executable(re-cd-track-tests tests/re_cd_track_tests.cpp)
    target_link_libraries(re-cd-track-tests PRIVATE darkreign-engine darkreign-instant-objects
        darkreign-editor-objects)
    add_test(NAME re-cd-track-tests COMMAND re-cd-track-tests
        "${audio_test_assets}" "${CMAKE_CURRENT_BINARY_DIR}/re-cd-track-scratch")
    set_tests_properties(re-cd-track-tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 15)

    if(UNIX)
        target_sources(re-audio-music-tests PRIVATE src/re/platform/dk_platform_posix.cpp)
        add_executable(re-legacy-audio-music-tests tests/re_audio_music_tests.cpp
            ports/portmaster/media/audio_backend.cpp ports/portmaster/runtime/asset_path.cpp)
        target_compile_definitions(re-legacy-audio-music-tests PRIVATE SDL_MAIN_HANDLED DARKREIGN_TEST_LEGACY_AUDIO)
        target_link_libraries(re-legacy-audio-music-tests PRIVATE ${audio_test_libs} Threads::Threads)
        add_test(NAME re-legacy-audio-music-tests COMMAND re-legacy-audio-music-tests
            "${audio_test_assets}" "${CMAKE_CURRENT_BINARY_DIR}/re-legacy-audio-music-scratch")
        set_tests_properties(re-legacy-audio-music-tests PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 15)
    endif()
endif()
