cmake_minimum_required(VERSION 3.16)
project(densha_de_go_cleanroom CXX)

enable_testing()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Global include path: all targets (incl. gfx tests that don't link dgf_gamelogic)
# resolve headers like graphics/conductor_ui.h via src/.
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)

# Clean-room Densha de Go! reimplementation.
# Phase 1: simulation core (headless, oracle-validated).
# Future phases add platform (SDL2/OpenAL), assets, renderer.

add_library(dgf_gamelogic INTERFACE)
target_compile_options(dgf_gamelogic INTERFACE -fno-fast-math -frounding-math -ffp-contract=off)
target_include_directories(dgf_gamelogic INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Oracle diff harness — validates physics/scoring against prototype_autodrive_logic.py
add_executable(dgf_oracle_test tests/oracle/oracle_diff_test.cpp)
target_link_libraries(dgf_oracle_test PRIVATE dgf_gamelogic)

# Headless ttTrainGo trace: replays a notch/brake script through physicsStep with the original's formation inputs and prints the
# registers in the original's units (run on the RPi5 lane next to tools/lane/orig_physics_probe.sh).
add_executable(dgf_physics_trace tools/physics_trace.cpp)
target_link_libraries(dgf_physics_trace PRIVATE dgf_gamelogic)

# The train physics in the original's units (km/h Speed register, real formation weight, notch-row motor force, smoothed brake
# release, grade) against anchors read from the running original (tests/physics_units_test.cpp header)
add_executable(dgf_physics_units_test tests/physics_units_test.cpp)
target_link_libraries(dgf_physics_units_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_physics_units_test COMMAND dgf_physics_units_test)

# Save format round-trip test
add_executable(dgf_save_test tests/save_test.cpp)
target_link_libraries(dgf_save_test PRIVATE dgf_gamelogic)

# ALLZ decompressor test (Phase 2: asset loaders)
add_executable(dgf_allz_test tests/allz_test.cpp)
target_link_libraries(dgf_allz_test PRIVATE dgf_gamelogic)

# Asset loader tests (Phase 2: DAT container, ALAR archive, ALSN sound)
add_executable(dgf_asset_test tests/asset_test.cpp)
target_link_libraries(dgf_asset_test PRIVATE dgf_gamelogic)

# Map data test (Phase 2: RouteTable, RailTable, EventTable, SigTrigger parsing)
add_executable(dgf_map_test tests/map_data_test.cpp)
target_link_libraries(dgf_map_test PRIVATE dgf_gamelogic)

# CPU bone-palette composition regression (Phase 4 renderer boundary)
add_executable(dgf_renderer_test tests/renderer_test.cpp)
target_link_libraries(dgf_renderer_test PRIVATE dgf_gamelogic)

add_executable(dgf_menu_background_test tests/menu_background_test.cpp)
target_link_libraries(dgf_menu_background_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_menu_background_test COMMAND dgf_menu_background_test)

# End-to-end integration test (Phase 6: real Yamanote route data → game loop)
add_executable(dgf_e2e_test tests/e2e_yamanote_test.cpp)
target_link_libraries(dgf_e2e_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_e2e_test COMMAND dgf_e2e_test)
set_tests_properties(dgf_e2e_test PROPERTIES WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# Route completion acceptance test (Phase 6: zero penalty accumulators)
add_executable(dgf_route_completion_test tests/route_completion_test.cpp)
target_link_libraries(dgf_route_completion_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_route_completion_test COMMAND dgf_route_completion_test)
set_tests_properties(dgf_route_completion_test PROPERTIES WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# Playable-slice flow test (schedule/chain/itinerary/menu/progression)
add_executable(dgf_playable_flow_test tests/playable_flow_test.cpp)
target_link_libraries(dgf_playable_flow_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_playable_flow_test COMMAND dgf_playable_flow_test)
set_tests_properties(dgf_playable_flow_test PROPERTIES WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# Station-stop judgement: eventStopLine 0x1be6cc (_RunMove == 0.0 && RUNNING && judgeStopLine(DistStop) == 1) and judgeStopLine 0x1c5fc8
add_executable(dgf_stop_judgement_test tests/stop_judgement_test.cpp)
target_link_libraries(dgf_stop_judgement_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_stop_judgement_test COMMAND dgf_stop_judgement_test)

add_executable(dgf_enjoy_judge_test tests/enjoy_judge_test.cpp)
target_link_libraries(dgf_enjoy_judge_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_enjoy_judge_test COMMAND dgf_enjoy_judge_test)

# Platform test (Phase A: input mapping, audio mixer routing, display config, flags)
add_executable(dgf_platform_test tests/platform_test.cpp)
target_link_libraries(dgf_platform_test PRIVATE dgf_gamelogic)

# Main entry point test (Phase A: flag parsing, game loop integration, frame timer)
add_executable(dgf_main_test tests/main_test.cpp)
target_link_libraries(dgf_main_test PRIVATE dgf_gamelogic)

# ── Game executable (Phase A: SDL2 + OpenAL + GL 3.3) ──
# Finds SDL2 and OpenAL if available; falls back to headless mode if not.
# Define DGF_HAS_SDL2 when SDL2 is found, DGF_HAS_OPENAL when OpenAL is found.
find_package(SDL2 QUIET)
find_package(OpenAL QUIET)
find_package(OpenGL QUIET)
find_package(Vorbis QUIET)
if(NOT Vorbis_FOUND)
    # Fallback: check for libvorbis headers directly
    find_path(VORBIS_INCLUDE_DIR vorbis/vorbisfile.h)
    find_library(VORBIS_LIBRARY NAMES vorbisfile)
    find_library(VORBIS_ENCODER_LIBRARY NAMES vorbisenc)
    find_library(OGG_LIBRARY NAMES ogg)
    if(VORBIS_INCLUDE_DIR AND VORBIS_LIBRARY)
        set(Vorbis_FOUND TRUE)
    endif()
endif()
# SDL2 fallback: no SDL2 CMake config on some multiarch installs (e.g. 32-bit
# armhf); find the headers + lib directly.
if(NOT SDL2_FOUND)
    find_path(SDL2_INCLUDE_DIR SDL2/SDL.h)
    find_library(SDL2_FALLBACK_LIB NAMES SDL2-2.0 SDL2)
    if(SDL2_INCLUDE_DIR AND SDL2_FALLBACK_LIB)
        set(SDL2_FOUND TRUE)
        set(SDL2_LIBRARIES ${SDL2_FALLBACK_LIB})
        set(SDL2_INCLUDE_DIRS ${SDL2_INCLUDE_DIR} ${SDL2_INCLUDE_DIR}/SDL2)
    endif()
endif()
# libatomic: 32-bit armhf installs only libatomic.so.1 (no .so dev symlink);
# resolve the full path when -latomic would fail.
find_library(DGF_ATOMIC_LIB NAMES atomic)
if(NOT DGF_ATOMIC_LIB)
    find_file(DGF_ATOMIC_LIB libatomic.so.1 PATHS /usr/lib/arm-linux-gnueabihf)
endif()
# Resolve the link form: the full path (armhf has no .so) or the -l name (host).
if(DGF_ATOMIC_LIB)
    set(DGF_ATOMIC_LINK ${DGF_ATOMIC_LIB})
else()
    set(DGF_ATOMIC_LINK atomic)
endif()
if(APPLE)
    # macOS has no libatomic: the 64-bit atomics come from the compiler/libc++ runtime.
    set(DGF_ATOMIC_LINK "")
endif()
# The dgf executable requires OpenGL (main.cpp uses glRenderer/GLRenderer
# unconditionally, 99 sites). On a cross build without GL (e.g. 32-bit ARM
# with no cross-compiled GL), only the headless test targets are built.
if(OpenGL_FOUND)
add_executable(dgf src/main.cpp src/platform/telemetry_arena.cpp)
target_include_directories(dgf PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(dgf PRIVATE dgf_gamelogic)
# libatomic: the 32-bit ARM RPi build needs it for the 64-bit atomics
# (undefined __atomic_fetch_add_8 without it); harmless on x86-64.
target_link_libraries(dgf PRIVATE ${DGF_ATOMIC_LINK})
if(MINGW)
    # The Windows exe ships alone (dgf.exe + SDL2.dll): a player's machine
    # has no mingw runtime, so libgcc_s_seh-1/libstdc++-6 must be linked
    # statically ("libgcc_s_seh-1.dll was not found" otherwise). libgcc's
    # unwinder and libstdc++'s pthread glue keep their winpthread refs
    # weak-undefined; pulling libwinpthread statically resolves them.
    target_link_options(dgf PRIVATE -static-libgcc -static-libstdc++
        -Wl,-Bstatic,--whole-archive,-lwinpthread,--no-whole-archive,-Bdynamic)
endif()
if(SDL2_FOUND)
    target_compile_definitions(dgf PRIVATE DGF_HAS_SDL2)
    target_link_libraries(dgf PRIVATE ${SDL2_LIBRARIES})
    target_include_directories(dgf PRIVATE ${SDL2_INCLUDE_DIRS})
    if(CMAKE_SYSTEM_NAME MATCHES "Linux")
        find_package(X11)
        if(X11_FOUND)
            # XSetInputFocus/XRaiseWindow: autodrive key-injection focus
            target_link_libraries(dgf PRIVATE ${X11_LIBRARIES})
        endif()
    endif()
    # OpenGL is needed for glClear, glClearColor, glDrawArrays (linked directly, not via SDL_GL_GetProcAddress)
    if(OpenGL_FOUND)
        target_link_libraries(dgf PRIVATE OpenGL::GL)
    endif()
    message(STATUS "SDL2 found — dgf executable will have window/input")
else()
    message(STATUS "SDL2 NOT found — dgf executable will run headless")
endif()
if(OpenAL_FOUND)
    target_compile_definitions(dgf PRIVATE DGF_HAS_OPENAL)
    # find_package(OpenAL) sets OPENAL_LIBRARY (file path), not OpenAL_LIBRARIES
    target_link_libraries(dgf PRIVATE ${OPENAL_LIBRARY})
    # The headers live outside the default search on non-Linux prefixes
    # (the macOS brew's /opt/homebrew/opt/openal-soft/include) — without
    # this the AL/al.h include fails there while Linux (the /usr/include
    # default) never notices.
    target_include_directories(dgf PRIVATE ${OPENAL_INCLUDE_DIR})
    message(STATUS "OpenAL found — dgf executable will have audio")
else()
    message(STATUS "OpenAL NOT found — dgf executable will run without audio")
endif()
if(Vorbis_FOUND)
    target_compile_definitions(dgf PRIVATE DGF_HAS_VORBIS)
    if(VORBIS_LIBRARY)
        target_link_libraries(dgf PRIVATE ${VORBIS_LIBRARY})
    endif()
    if(VORBIS_ENCODER_LIBRARY)
        target_link_libraries(dgf PRIVATE ${VORBIS_ENCODER_LIBRARY})
    endif()
    if(OGG_LIBRARY)
        target_link_libraries(dgf PRIVATE ${OGG_LIBRARY})
    endif()
    if(VORBIS_INCLUDE_DIR)
        target_include_directories(dgf PRIVATE ${VORBIS_INCLUDE_DIR})
    endif()
    message(STATUS "Vorbis found — dgf executable will have Ogg Vorbis decode")
else()
    message(STATUS "Vorbis NOT found — dgf executable will run without Ogg Vorbis decode")
endif()
else()
    message(STATUS "OpenGL NOT found — dgf executable will not be built (GL required); test targets only")
endif()

add_test(NAME dgf_main_test COMMAND dgf_main_test)


# Asset pipeline test (Phase B: route loading, MotorCapa tables, route selection)
add_executable(dgf_asset_pipeline_test tests/asset_pipeline_test.cpp)
target_link_libraries(dgf_asset_pipeline_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_asset_pipeline_test COMMAND dgf_asset_pipeline_test)

# 64-bit atomics need libatomic on armv7 (job_pool/render_thread); harmless on
# x86-64 where libatomic is a shim over native instructions.
include(CheckLibraryExists)
check_library_exists(atomic __atomic_load_8 "" DGF_HAVE_LIBATOMIC)
if(OpenGL_FOUND AND DGF_HAVE_LIBATOMIC)
    target_link_libraries(dgf PRIVATE ${DGF_ATOMIC_LINK})
endif()
# Game flow test (Phase E: menu flow, gameplay flow, save round-trip)
add_executable(dgf_game_flow_test tests/game_flow_test.cpp)
target_link_libraries(dgf_game_flow_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_game_flow_test COMMAND dgf_game_flow_test)

# PCM playlist machine + StationAnnounce over the annsttbl playlists (departure intro announcements)
# DGF_PCM_PLAYS: the captured PCM plays of the original replace the voice model's frame counts (the lane's conductor / lecture pin, src/sound/pcm_voice.h).
add_executable(dgf_pcm_pin_test tests/pcm_pin_test.cpp)
target_link_libraries(dgf_pcm_pin_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_pcm_pin_test COMMAND dgf_pcm_pin_test)
add_test(NAME dgf_pcm_pin_off_test COMMAND dgf_pcm_pin_test --off)
add_executable(dgf_pcm_playlist_test tests/pcm_playlist_test.cpp)
target_link_libraries(dgf_pcm_playlist_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_pcm_playlist_test COMMAND dgf_pcm_playlist_test)
# PcmMan one tick after the end flag is the original's order and the default (DGF_PCM_LIST_LAG=1 spells it out); DGF_PCM_LIST_LAG=0 is the opt-out (the old same-tick order)
add_test(NAME dgf_pcm_playlist_lag_test COMMAND dgf_pcm_playlist_test)
set_tests_properties(dgf_pcm_playlist_lag_test PROPERTIES ENVIRONMENT "DGF_PCM_LIST_LAG=1")
add_test(NAME dgf_pcm_playlist_nolag_test COMMAND dgf_pcm_playlist_test)
set_tests_properties(dgf_pcm_playlist_nolag_test PROPERTIES ENVIRONMENT "DGF_PCM_LIST_LAG=0")

# fadeInMap / mapFade / procFade: the hold and fade-in of startMapFunc against the decompile
add_executable(dgf_fade_in_map_test tests/fade_in_map_test.cpp)
target_link_libraries(dgf_fade_in_map_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_fade_in_map_test COMMAND dgf_fade_in_map_test)

# InitTimeCtl(1): the clock step of a leg start (adjust word, tolerance)
add_executable(dgf_init_time_ctl_test tests/init_time_ctl_test.cpp)
target_link_libraries(dgf_init_time_ctl_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_init_time_ctl_test COMMAND dgf_init_time_ctl_test)
# The HUD clock at a station departure, pinned to the original's series (clock audit 2026-11-10).
add_executable(dgf_clock_audit_test tests/clock_audit_test.cpp)
target_link_libraries(dgf_clock_audit_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_clock_audit_test COMMAND dgf_clock_audit_test)

# The station start sign: EntryDispStartStation / ProcStationStart / InProc / OutProc
add_executable(dgf_start_sign_test tests/start_sign_test.cpp)
target_link_libraries(dgf_start_sign_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_start_sign_test COMMAND dgf_start_sign_test)

# The life widget's maximum (getMaxLife 0x1cbefc through the HUD feed)
add_executable(dgf_hud_maxlife_test tests/hud_maxlife_test.cpp)
target_link_libraries(dgf_hud_maxlife_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_hud_maxlife_test COMMAND dgf_hud_maxlife_test)
# the __readwait frame of the other trains (taikou_run.h readwaitMoves)
add_executable(dgf_taikou_readwait_frame_test tests/taikou_readwait_frame_test.cpp)
target_link_libraries(dgf_taikou_readwait_frame_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_taikou_readwait_frame_test COMMAND dgf_taikou_readwait_frame_test)
add_executable(dgf_taikou_read_wait_test tests/taikou_read_wait_test.cpp)
target_link_libraries(dgf_taikou_read_wait_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_taikou_read_wait_test COMMAND dgf_taikou_read_wait_test)

# The start demo: the loading display and the pre-departure demo of GameTask's startDemo loops
add_executable(dgf_start_demo_test tests/start_demo_test.cpp)
target_link_libraries(dgf_start_demo_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_start_demo_test COMMAND dgf_start_demo_test)

# The T8 CLUT order of CreateALTexture 0x197a2c (decodeTxmToRgba unswizzleT8)
add_executable(dgf_txm_t8_swizzle_test tests/txm_t8_swizzle_test.cpp)
target_link_libraries(dgf_txm_t8_swizzle_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_txm_t8_swizzle_test COMMAND dgf_txm_t8_swizzle_test)
# The menu photographs as the original uploads them (GL recorder payload tokens; needs the game data, exit 77 without it)
add_executable(dgf_menu_bg_upload_test tests/menu_bg_upload_test.cpp)
target_link_libraries(dgf_menu_bg_upload_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_menu_bg_upload_test COMMAND dgf_menu_bg_upload_test)
set_tests_properties(dgf_menu_bg_upload_test PROPERTIES SKIP_RETURN_CODE 77)

# Playthrough test (scoring judges, game-over, station arrival, controller, HUD, audio, save, menu, video)
add_executable(dgf_playthrough_test tests/playthrough_test.cpp)
target_link_libraries(dgf_playthrough_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_playthrough_test COMMAND dgf_playthrough_test)

# Draw pipeline test (Phase 4: deferred packet renderer — opcode table,
# writer→executor round-trip, order tags, render thread, job pool)
add_executable(dgf_draw_pipeline_test tests/draw_pipeline_test.cpp)
target_link_libraries(dgf_draw_pipeline_test PRIVATE dgf_gamelogic)
target_link_libraries(dgf_draw_pipeline_test PRIVATE ${DGF_ATOMIC_LINK})
target_compile_definitions(dgf_draw_pipeline_test PRIVATE
    DGF_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# Audio pipeline test (real .asn decode: ALSN header + Ogg Vorbis payload,
# voice-pool contract, Bgm* API state machine and volume scale)
add_executable(dgf_audio_test tests/audio_test.cpp)
target_link_libraries(dgf_audio_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_audio_test COMMAND dgf_audio_test)
if(Vorbis_FOUND)
    target_compile_definitions(dgf_audio_test PRIVATE DGF_HAS_VORBIS)
    if(VORBIS_INCLUDE_DIR)
        # (headers outside the default search path, e.g. a user-space prefix)
        target_include_directories(dgf_audio_test PRIVATE ${VORBIS_INCLUDE_DIR})
    endif()
    if(VORBIS_LIBRARY)
        target_link_libraries(dgf_audio_test PRIVATE ${VORBIS_LIBRARY})
    endif()
    if(OGG_LIBRARY)
        target_link_libraries(dgf_audio_test PRIVATE ${OGG_LIBRARY})
    endif()
endif()

# Weather/particle test (FallRain family: init/teardown, zone walk over the
# embedded rain_tbl, intensity ramp, 4-state dispatch, spawn caps)
add_executable(dgf_weather_test tests/weather_test.cpp)
target_link_libraries(dgf_weather_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_weather_test COMMAND dgf_weather_test)
add_executable(dgf_weather_start_test tests/weather_start_test.cpp)
target_link_libraries(dgf_weather_start_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_weather_start_test COMMAND dgf_weather_start_test)
# Sun-flare test (SunFlare family: init/teardown, zone walk, fixed-point
# alpha ramp, sun-poly colour update, sprite hide/show)
add_executable(dgf_gfx_sunflare_test tests/gfx_sunflare_test.cpp)
target_link_libraries(dgf_gfx_sunflare_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sunflare_test COMMAND dgf_gfx_sunflare_test)
# RendMap driver test (map-view driver: gate, RefleSoff wrap, side effects,
# display limits)
add_executable(dgf_gfx_rendmap_test tests/gfx_rendmap_test.cpp)
target_link_libraries(dgf_gfx_rendmap_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_rendmap_test COMMAND dgf_gfx_rendmap_test)
# 2D sprite system (procSprMove 0x20db60 + procSprAttach 0x20d988): per-frame
# sprite interpolation (float/int lerp) + object attachment.
add_executable(dgf_gfx_sprite_system_test tests/gfx_sprite_system_test.cpp)
target_link_libraries(dgf_gfx_sprite_system_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sprite_system_test COMMAND dgf_gfx_sprite_system_test)
# viewFinalToMatrix44 builder test (the base-space world->view matrix)
add_executable(dgf_gfx_viewmatrix_test tests/gfx_viewmatrix_test.cpp)
target_link_libraries(dgf_gfx_viewmatrix_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_viewmatrix_test COMMAND dgf_gfx_viewmatrix_test)
# MapAnimModAll byte-exact port test (0x1ef094: record advance, wrap, tail)
add_executable(dgf_gfx_mapanimmodall_test tests/map_anim_mod_all_test.cpp)
target_link_libraries(dgf_gfx_mapanimmodall_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_mapanimmodall_test COMMAND dgf_gfx_mapanimmodall_test)
add_executable(dgf_event_test tests/event_test.cpp)
target_link_libraries(dgf_event_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_event_test COMMAND dgf_event_test)
# the limit-end pairing pass of trEvInitMainEventTable (0x1c1adc tail)
add_executable(dgf_event_pair_test tests/event_pair_test.cpp)
target_link_libraries(dgf_event_pair_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_event_pair_test COMMAND dgf_event_pair_test)
add_executable(dgf_ats_front_test tests/ats_front_test.cpp)
target_link_libraries(dgf_ats_front_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_ats_front_test COMMAND dgf_ats_front_test)
# controlAts 0x1bd220: the stop ATS of the stop-line overrun times out on its first frame (local/research/natural_drive_census_2026-11-12.md)
add_executable(dgf_ats_stop_test tests/ats_stop_test.cpp)
target_link_libraries(dgf_ats_stop_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_ats_stop_test COMMAND dgf_ats_stop_test)
# The section gate of the event cursors (checkEventFunc_sub 0x1bb128: groups 0 and 3, head and tail scan; _NowSection 0x6ec174; local/research/event_system_2026-11-12.md)
add_executable(dgf_event_section_test tests/event_section_test.cpp)
target_link_libraries(dgf_event_section_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_event_section_test COMMAND dgf_event_section_test)
# DGF_SHIM_COMPAT=1 (older name DGF_SHIM_NOFORCE=1): setNochBrake's gate of the patched original the RPi5 census runs under (the shim skips the 0x204 forced path; event-system study 2026-11-12)
add_executable(dgf_nochbrake_shim_test tests/nochbrake_shim_test.cpp)
target_link_libraries(dgf_nochbrake_shim_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_nochbrake_shim_test COMMAND dgf_nochbrake_shim_test)
# setNochBrake 0x200630's forced path as the REAL game runs it (shim audit 2026-11-13, local/research/shim_audit_2026-11-13.md): one program, four modes selected by the environment of the ctest entry
add_executable(dgf_nochbrake_real_test tests/nochbrake_real_test.cpp)
target_link_libraries(dgf_nochbrake_real_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_nochbrake_real_test COMMAND dgf_nochbrake_real_test)
add_test(NAME dgf_nochbrake_compat_test COMMAND dgf_nochbrake_real_test)
set_tests_properties(dgf_nochbrake_compat_test PROPERTIES ENVIRONMENT "DGF_SHIM_COMPAT=1")
add_test(NAME dgf_nochbrake_alias_test COMMAND dgf_nochbrake_real_test)
set_tests_properties(dgf_nochbrake_alias_test PROPERTIES ENVIRONMENT "DGF_SHIM_NOFORCE=1")
add_test(NAME dgf_nochbrake_legacy_test COMMAND dgf_nochbrake_real_test)
set_tests_properties(dgf_nochbrake_legacy_test PROPERTIES ENVIRONMENT "DGF_EB_LEVER=0")
# The other-train (taikou) run system against the probed original (gamelogic/taikou_run.h)
add_executable(dgf_taikou_run_test tests/taikou_run_test.cpp)
target_link_libraries(dgf_taikou_run_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_taikou_run_test COMMAND dgf_taikou_run_test)
add_executable(dgf_train_bri_test tests/train_bri_test.cpp)
target_link_libraries(dgf_train_bri_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_train_bri_test COMMAND dgf_train_bri_test)
# GameMappingDataMap's OKI_TAG delete/flag pass (graphics/oki_stage_flags.h) against the ELF's stage lists
add_executable(dgf_oki_stage_flags_test tests/oki_stage_flags_test.cpp)
target_link_libraries(dgf_oki_stage_flags_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_oki_stage_flags_test COMMAND dgf_oki_stage_flags_test)

# The stage's map-animation tag list (the blinking crossing lamps) bound to MapAnimModAll / GetAnimOkiID (graphics/map_anim_stage.h; ELF tables _MapOkiAnimTable_Tokaido / _Chuo).
# The tunnel flag at the 0xb4 / 0xb5 sound-group events (setSideWindSE 0x1bbdd8: setTunnelFlg(1)).
add_executable(dgf_tunnel_flag_test tests/tunnel_flag_test.cpp)
target_link_libraries(dgf_tunnel_flag_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_tunnel_flag_test COMMAND dgf_tunnel_flag_test)

# The event cursors at the stop start of a later leg go back to the leg's seat after a stop-line overrun (trStSetMainStationEvent 0x20e870; Chuo 13 leg 4: the 0xb5 tunnel entry fires again, the original's row 3896).
add_executable(dgf_end_hold_test tests/end_hold_test.cpp)
target_link_libraries(dgf_end_hold_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_end_hold_test COMMAND dgf_end_hold_test)
add_executable(dgf_leg_tap_ref_test tests/leg_tap_ref_test.cpp)
target_link_libraries(dgf_leg_tap_ref_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_leg_tap_ref_test COMMAND dgf_leg_tap_ref_test)
add_test(NAME dgf_leg_tap_ref_optout_test COMMAND dgf_leg_tap_ref_test --optout)
set_tests_properties(dgf_leg_tap_ref_optout_test PROPERTIES ENVIRONMENT "DGF_LEG_SECTION_SE=0")
add_executable(dgf_leg_reseat_test tests/leg_reseat_test.cpp)
target_link_libraries(dgf_leg_reseat_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_leg_reseat_test COMMAND dgf_leg_reseat_test)
add_test(NAME dgf_leg_reseat_optout_test COMMAND dgf_leg_reseat_test --optout)
set_tests_properties(dgf_leg_reseat_optout_test PROPERTIES ENVIRONMENT "DGF_LEG_EVRESEAT=0")

# The navi strip's signal aspect (getTriggerSignal 0x1bcc2c + choiceSinal 0x1bcf08).
add_executable(dgf_navi_signal_aspect_test tests/navi_signal_aspect_test.cpp)
target_link_libraries(dgf_navi_signal_aspect_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_navi_signal_aspect_test COMMAND dgf_navi_signal_aspect_test)

# The time challenge's base time GetStartTime(stationStatus + 8): the active row, passes included (getDispData 0x1d9c54).
add_executable(dgf_teitsu_start_time_test tests/teitsu_start_time_test.cpp)
target_link_libraries(dgf_teitsu_start_time_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_teitsu_start_time_test COMMAND dgf_teitsu_start_time_test)

add_executable(dgf_map_anim_stage_test tests/map_anim_stage_test.cpp)
target_link_libraries(dgf_map_anim_stage_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_map_anim_stage_test COMMAND dgf_map_anim_stage_test)
add_executable(dgf_hud_data_test tests/hud_data_test.cpp)
target_link_libraries(dgf_hud_data_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_hud_data_test COMMAND dgf_hud_data_test)
add_executable(dgf_menu_flows_test tests/menu_flows_test.cpp)
target_link_libraries(dgf_menu_flows_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_menu_flows_test COMMAND dgf_menu_flows_test)
add_executable(dgf_visuals_test tests/visuals_test.cpp)
target_link_libraries(dgf_visuals_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_visuals_test COMMAND dgf_visuals_test)
add_executable(dgf_lines_test tests/lines_test.cpp)
target_link_libraries(dgf_lines_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_lines_test COMMAND dgf_lines_test)
add_executable(dgf_conductor_test tests/conductor_test.cpp)
target_link_libraries(dgf_conductor_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_conductor_test COMMAND dgf_conductor_test)
add_executable(dgf_replay_test tests/replay_test.cpp)
target_link_libraries(dgf_replay_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_replay_test COMMAND dgf_replay_test)
add_executable(dgf_save_flow_test tests/save_flow_test.cpp)
target_link_libraries(dgf_save_flow_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_save_flow_test COMMAND dgf_save_flow_test)
add_executable(dgf_station_result_test tests/station_result_test.cpp)
target_link_libraries(dgf_station_result_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_station_result_test COMMAND dgf_station_result_test)
add_executable(dgf_ams_decode_test tests/ams_decode_test.cpp)
target_link_libraries(dgf_ams_decode_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_ams_decode_test COMMAND dgf_ams_decode_test)

# Multi-mesh oki models (ams_oki.h amsOkiExtraMeshIds): the ALOD object definitions with a second mesh node (pcomg_s010_1.ams ...), counts per line archive (needs DGF_DATA_DIR).
add_executable(dgf_oki_multimesh_test tests/oki_multimesh_test.cpp)
target_link_libraries(dgf_oki_multimesh_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_oki_multimesh_test COMMAND dgf_oki_multimesh_test)
set_tests_properties(dgf_oki_multimesh_test PROPERTIES SKIP_RETURN_CODE 77)
# the descriptor-driven ALMS block decoder (ALAmsMeshBlockV9Imp::CreateWork 0x332fc0): all 116,984 blocks of the shipped archives, the 13-byte kind bit for bit against the frozen old decoder,
# the stride 9 / 15 / 17 kinds (120 blocks the old decoder dropped), the stride-15 meshes against the sun flare decoder
add_executable(dgf_ams_block_kinds_test tests/ams_block_kinds_test.cpp)
target_link_libraries(dgf_ams_block_kinds_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_ams_block_kinds_test COMMAND dgf_ams_block_kinds_test)
add_executable(dgf_txm_decode_test tests/txm_decode_test.cpp)
target_link_libraries(dgf_txm_decode_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_txm_decode_test COMMAND dgf_txm_decode_test)
add_executable(dgf_join_car_decode_test tests/join_car_decode_test.cpp)
target_link_libraries(dgf_join_car_decode_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_join_car_decode_test COMMAND dgf_join_car_decode_test)
add_executable(dgf_train_model_test tests/train_model_test.cpp)
target_link_libraries(dgf_train_model_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_train_model_test COMMAND dgf_train_model_test)
# The destination-sign (zz) copy selection of __settrainobjlink 0x1b2478 (waynoA / waynoB bank rule), against the ELF's link tables and the Data archives
add_executable(dgf_train_sign_test tests/train_sign_test.cpp)
target_link_libraries(dgf_train_sign_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_train_sign_test COMMAND dgf_train_sign_test)

# Cab-view ego headlight patch (InitTrainLight/DispTrainLight, 2026-08-11g).
# The geometry half needs the shipped rain_pdb.dat: the test finds it under
# DGF_DATA_DIR (or DGF_RAIN_PDB); without a path it still locks every
# disassembled constant and skips the decode.
add_executable(dgf_train_light_test tests/train_light_test.cpp)
target_link_libraries(dgf_train_light_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_train_light_test COMMAND dgf_train_light_test)

# The overhead wire pass's strip alpha law and alpha-test constants (trRilRendWall2 0x206b0c; the uAlphaRef 128/255 of the original's GL trace).
add_executable(dgf_wire_alpha_test tests/wire_alpha_test.cpp)
add_test(NAME dgf_wire_alpha_test COMMAND dgf_wire_alpha_test)

# Draw-stream diff tool (tools/lane/draw_stream_diff.py): planted differences in synthetic GLDT captures must come out as
# exactly the expected matched / near / off / orig-only / impl-only / state-diff counts (needs python3 with numpy + scipy).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME dgf_draw_stream_diff_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/draw_stream_diff_test.py)
    # exit code 77 = numpy / scipy missing (the RPi5 lane's python has numpy only): skipped, not failed
    set_tests_properties(dgf_draw_stream_diff_test PROPERTIES SKIP_RETURN_CODE 77)
    # 2D (menu / HUD sprite) draw-stream diff (tools/lane/draw_stream_diff_2d.py): planted quad / state / order differences
    add_test(NAME dgf_draw_stream_diff_2d_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/draw_stream_diff_2d_test.py)
    set_tests_properties(dgf_draw_stream_diff_2d_test PROPERTIES SKIP_RETURN_CODE 77)
    # the menu-sequence scenarios: original driver and port replay generated from one scenario (key latency 4, recorder windows; tools/lane/mseq_scen.py; pure python)
    add_test(NAME dgf_mseq_scen_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/mseq_scen_test.py)
    # state-word pairing of the original's sequence stops with the port's per-frame trace (tools/lane/seq_pair.py; pure python)
    add_test(NAME dgf_seq_pair_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/seq_pair_test.py)
    # the pause / game-over stops against the port's [pause] / [gmover] rows (tools/lane/seq_pause_pair.py; pure python)
    add_test(NAME dgf_seq_pause_pair_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/seq_pause_pair_test.py)
    # the start-frame residual method (tools/lane/agree_mask.py, orig_tick_match.py, series_cmp.py): the port's error where two originals agree, the harness frame's tick, the best swap of a series
    add_test(NAME dgf_agree_mask_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/agree_mask_test.py)
    set_tests_properties(dgf_agree_mask_test PROPERTIES SKIP_RETURN_CODE 77)
    # the game-over / Continue-prompt stops paired with the port's [gmover] rows by the tick (tools/lane/over_pairs_by_frame.py; pure python)
    add_test(NAME dgf_over_pairs_by_frame_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/over_pairs_by_frame_test.py)
    # the [sprdump] line of a per-vertex colour quad (the grade-bar quads, gl_renderer.h rec.corner) parses like a flat box record (tools/lane/seq_sprdump_cmp.py)
    add_test(NAME dgf_seq_sprdump_corner_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/seq_sprdump_corner_test.py)
    # station-result lane: the state-keyed pairing of the original's dense capture with the port's [walk] rows (tools/lane/result_map.py)
    add_test(NAME dgf_result_map_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/result_map_test.py)
    # along-route census rows (tools/lane/census_diff.py) on the same synthetic pair, the original's frame gzipped like the frame-gated copies
    add_test(NAME dgf_census_diff_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/census_diff_test.py)
    set_tests_properties(dgf_census_diff_test PROPERTIES SKIP_RETURN_CODE 77)
    # the pixel census of originals recorded without a GL ring (tools/lane/census_pix.py): a planted pixel difference is attributed to the port's label / family
    add_test(NAME dgf_census_pix_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/census_pix_test.py)
    set_tests_properties(dgf_census_pix_test PROPERTIES SKIP_RETURN_CODE 77)
    # the lever table of the natural-drive census (tools/lane/nat_lever_table.py): live segments of the original's timeline.csv, gap filling
    add_test(NAME dgf_nat_lever_table_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/nat_lever_table_test.py)
    # the natural-drive census plan / pairing tools on a synthetic hold (alignment, effect-placed keys, rand index, per-tick pairing with the other-train snapshot lag)
    add_test(NAME dgf_nat_tools_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/nat_tools_test.py)
    # nat_pair.py's speed-limit / ATS / condition words ([nat3] line) and pair_cmp.py (the event-system study 2026-11-12)
    add_test(NAME dgf_pair_words_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/pair_words_test.py)
    # the original's runtime event lists of Osaka 31 (tests/oracle/orig_evlists_osaka31_leg1.json) as the oracle of tools/lane/evl_cmp.py (types, sections, absolute float32 positions)
    add_test(NAME dgf_evl_cmp_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/evl_cmp_test.py)
    # tools/lane/lamp_law.py: the original's crossing-lamp counter law from the live-list words, and the port's [nat4] lines against it (item 6 of the study)
    add_test(NAME dgf_lamp_law_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/lamp_law_test.py)
    # coverage census tools (tools/lane/cov_features.py, cov_annot.py, cov_table.py, cov_manifest_fix.py; pure python)
    add_test(NAME dgf_cov_tools_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/cov_tools_test.py)
    # stop-window / weather census tools (STOPWIN plan lines of tools/lane/orig_nat_census.sh, weather_extra_words.h, rand_pair.py; pure python)
    add_test(NAME dgf_stopwin_tools_test
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/stopwin_tools_test.py)
    add_test(NAME dgf_nat_dense_selftest
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/lane/nat_dense.py selftest)
endif()

# Per-car train native ports: _lightscale (0x1b4868) and __settrainattr
# (0x1b259c). The ports store pointers as uint32_t, so the fixture uses a
# MAP_32BIT region (like the gfx pointer tests).
add_executable(dgf_train_native_ports_test tests/train_native_ports_test.cpp)
target_link_libraries(dgf_train_native_ports_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_train_native_ports_test COMMAND dgf_train_native_ports_test)
# Speedometer driver port: procSpeedMeter (0x1d60a4) — the fade state
# machine (cases 1-4), the warning icon counter, and the alpha gate.
add_executable(dgf_speedmeter_test tests/speedmeter_test.cpp)
target_link_libraries(dgf_speedmeter_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_speedmeter_test COMMAND dgf_speedmeter_test)

# Notch/brake gauge driver port: procNochBrake (0x1d5959) + __update_drawparts
# (0x1d505d) - the skin-0/skin-2 record writes, the fade state machine, the
# 0xb0-stride skin-change block, and the final-fade epilogue rounding.
add_executable(dgf_nochbrake_test tests/nochbrake_test.cpp)
target_link_libraries(dgf_nochbrake_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_nochbrake_test COMMAND dgf_nochbrake_test)

# Score HUD driver port: procScore (0x1d6551) - the fade state machine, the
# count-up step-clamp, the 6 score digits + 3 count records, and the
# final-fade epilogue.
add_executable(dgf_score_test tests/score_test.cpp)
target_link_libraries(dgf_score_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_score_test COMMAND dgf_score_test)
add_executable(dgf_scoresubj_test tests/scoresubj_test.cpp)
target_link_libraries(dgf_scoresubj_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_scoresubj_test COMMAND dgf_scoresubj_test)

# ATC signal-guide icon queue driver port: procGuide (0x1cfc38) - the 3-slot
# SoA fade machine (states 1-4), the not-armed/armed countdown+blink state 3
# (arm the target record: +0x28/+0x24/+0x34), the pause gate, and the common
# alpha epilogue (anim * round(blink*fade/128)/128, scaled by alphatbl) written
# to the 4 quad-vertex colour words of the 5 records per slot.
add_executable(dgf_guide_test tests/guide_test.cpp)
target_link_libraries(dgf_guide_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_guide_test COMMAND dgf_guide_test)

# Reaction state machine + alpha ramp (0x1d5ee4 procReaction): case dispatch,
# schedule-table cycling (entry/frame/total/duration/last-flag), txm head load
# on entry change, alphatbl[2]/[3] ramp, target arm (navi/fade-out), and the
# epilogue baseAlpha/alpha byte writes.
add_executable(dgf_reaction_test tests/reaction_test.cpp)
target_link_libraries(dgf_reaction_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_reaction_test COMMAND dgf_reaction_test)

# Intro-text overlay fade driver port: procIntroduction (0x1d00f8) - the 128-frame
# linear fade over 4 text records (frame +1 fade-in / -2 fade-out, the 0x80000000
# hidden bit on state-4 exit, and the floor(anim*frame/128) alpha written to the
# 4 quad-vertex colour words of all 4 records).
add_executable(dgf_intro_test tests/intro_test.cpp)
target_link_libraries(dgf_intro_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_intro_test COMMAND dgf_intro_test)

# Draw-time HUD fade driver port: procDiatime (0x1ce161) - the draw-time
# state machine (fade shell cases 1-4 over the 0x6d4890 state block), the
# val ramp (±8, clamped 0..0x80), and the epilogue alpha (gameSpAnim * val /
# 128 scaled by alphatbl) written to the 4 quad-vertex colour words of each
# diatime record.
add_executable(dgf_diatime_test tests/diatime_test.cpp)
target_link_libraries(dgf_diatime_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_diatime_test COMMAND dgf_diatime_test)

add_executable(dgf_dist_test tests/dist_test.cpp)
target_link_libraries(dgf_dist_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_dist_test COMMAND dgf_dist_test)

add_executable(dgf_dist_meter_update_test tests/dist_meter_update_test.cpp)
target_link_libraries(dgf_dist_meter_update_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_dist_meter_update_test COMMAND dgf_dist_meter_update_test)
add_executable(dgf_guide_port_test tests/guide_port_test.cpp)
target_link_libraries(dgf_guide_port_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_guide_port_test COMMAND dgf_guide_port_test)
add_executable(dgf_guide_handover_test tests/guide_handover_test.cpp)
target_link_libraries(dgf_guide_handover_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_guide_handover_test COMMAND dgf_guide_handover_test)

add_executable(dgf_gsensor_test tests/gsensor_test.cpp)
target_link_libraries(dgf_gsensor_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gsensor_test COMMAND dgf_gsensor_test)

add_executable(dgf_drawtime_test tests/drawtime_test.cpp)
target_link_libraries(dgf_drawtime_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_drawtime_test COMMAND dgf_drawtime_test)

add_executable(dgf_navi_test tests/navi_test.cpp)
target_link_libraries(dgf_navi_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_navi_test COMMAND dgf_navi_test)

add_executable(dgf_spsign_test tests/spsign_test.cpp)
target_link_libraries(dgf_spsign_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_spsign_test COMMAND dgf_spsign_test)

add_executable(dgf_carlight_test tests/carlight_test.cpp)
target_link_libraries(dgf_carlight_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_carlight_test COMMAND dgf_carlight_test)
# the CarLight machine and procGuide's countdown against the rows of a frame-gated run of the original (Chuo 13), and their behaviour under the pause
add_executable(dgf_carlight_guide_timeline_test tests/carlight_guide_timeline_test.cpp)
target_link_libraries(dgf_carlight_guide_timeline_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_carlight_guide_timeline_test COMMAND dgf_carlight_guide_timeline_test)

add_executable(dgf_fade_test tests/fade_test.cpp)
target_link_libraries(dgf_fade_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_fade_test COMMAND dgf_fade_test)

add_executable(dgf_ttdb_polynum_test tests/ttdb_polynum_test.cpp)
target_link_libraries(dgf_ttdb_polynum_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_ttdb_polynum_test COMMAND dgf_ttdb_polynum_test)

add_executable(dgf_checkMenuTrainExist_test tests/checkMenuTrainExist_test.cpp)
target_link_libraries(dgf_checkMenuTrainExist_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_checkMenuTrainExist_test COMMAND dgf_checkMenuTrainExist_test)
add_executable(dgf_entryFastSprite1_test tests/entryFastSprite1_test.cpp)
target_link_libraries(dgf_entryFastSprite1_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_entryFastSprite1_test COMMAND dgf_entryFastSprite1_test)
add_executable(dgf_entryFastBox_test tests/entryFastBox_test.cpp)
target_link_libraries(dgf_entryFastBox_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_entryFastBox_test COMMAND dgf_entryFastBox_test)
add_executable(dgf_hud_poly_drain_test tests/hud_poly_drain_test.cpp)
target_link_libraries(dgf_hud_poly_drain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_hud_poly_drain_test COMMAND dgf_hud_poly_drain_test)
add_executable(dgf_hud_poly_ghost_test tests/hud_poly_ghost_test.cpp)
target_link_libraries(dgf_hud_poly_ghost_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_hud_poly_ghost_test COMMAND dgf_hud_poly_ghost_test)
# The per-vertex colour quads of the box pool: one corner record each, not 888 cells (DGF_POLY_GRADIENT_QUAD)
add_executable(dgf_hud_poly_gradient_test tests/hud_poly_gradient_test.cpp)
target_link_libraries(dgf_hud_poly_gradient_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_hud_poly_gradient_test COMMAND dgf_hud_poly_gradient_test)
add_executable(dgf_gm_over_test tests/gm_over_test.cpp)
target_link_libraries(dgf_gm_over_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gm_over_test COMMAND dgf_gm_over_test)
add_executable(dgf_pause_menu_test tests/pause_menu_test.cpp)
target_link_libraries(dgf_pause_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_pause_menu_test COMMAND dgf_pause_menu_test)
add_executable(dgf_station_int_route_test tests/station_int_route_test.cpp)
target_link_libraries(dgf_station_int_route_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_station_int_route_test COMMAND dgf_station_int_route_test)
add_executable(dgf_fade_out_map_test tests/fade_out_map_test.cpp)
target_link_libraries(dgf_fade_out_map_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_fade_out_map_test COMMAND dgf_fade_out_map_test)
add_executable(dgf_title_circle_test tests/title_circle_test.cpp)
target_link_libraries(dgf_title_circle_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_title_circle_test COMMAND dgf_title_circle_test)
add_executable(dgf_shade_set_locate_test tests/shade_set_locate_test.cpp)
target_link_libraries(dgf_shade_set_locate_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_shade_set_locate_test COMMAND dgf_shade_set_locate_test)
add_executable(dgf_game_result_test tests/game_result_test.cpp)
target_link_libraries(dgf_game_result_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_game_result_test COMMAND dgf_game_result_test)
add_executable(dgf_loot_menu_test tests/loot_menu_test.cpp)
target_link_libraries(dgf_loot_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_loot_menu_test COMMAND dgf_loot_menu_test)
add_executable(dgf_item_choice_test tests/item_choice_test.cpp)
target_link_libraries(dgf_item_choice_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_item_choice_test COMMAND dgf_item_choice_test)

add_executable(dgf_intro_menu_page_test tests/intro_menu_page_test.cpp)
target_link_libraries(dgf_intro_menu_page_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_intro_menu_page_test COMMAND dgf_intro_menu_page_test)
# The museum's photo ring (graphics/photo_menu.h: inPhotoMenu / Entry_PhotoMenuSprite / procPhotoMenu / outPhotoMenu / Photo_Key0..4)
add_executable(dgf_photo_menu_page_test tests/photo_menu_page_test.cpp)
target_link_libraries(dgf_photo_menu_page_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_photo_menu_page_test COMMAND dgf_photo_menu_page_test)
# The museum's model ring (graphics/model_menu.h: inModelMenu / Entry_ModelMenuSprite / procModelMenu / outModelMenu / Model_Key0..4)
add_executable(dgf_model_menu_page_test tests/model_menu_page_test.cpp)
target_link_libraries(dgf_model_menu_page_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_model_menu_page_test COMMAND dgf_model_menu_page_test)
# The museum's movie ring (graphics/movie_menu.h: inMovieMenu / procMovieMenu / outMovieMenu, movie_play's hand-off)
add_executable(dgf_movie_menu_page_test tests/movie_menu_page_test.cpp)
target_link_libraries(dgf_movie_menu_page_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_movie_menu_page_test COMMAND dgf_movie_menu_page_test)
# The camera of the museum's 3D train viewer (graphics/lib_train_model.h: __debugtraindispmove 0x1f6880 / __setcamerapos 0x1f67a0)
add_executable(dgf_lib_train_model_test tests/lib_train_model_test.cpp)
target_link_libraries(dgf_lib_train_model_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_lib_train_model_test COMMAND dgf_lib_train_model_test)
add_executable(dgf_exam_menu_test tests/exam_menu_test.cpp)
target_link_libraries(dgf_exam_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_exam_menu_test COMMAND dgf_exam_menu_test)
# The menu key word of the original's pad layer: a held key = one pulse (evdev route), the raw-pad repeat generator (first repeat 22 frames, then every 3)
add_executable(dgf_title_shadow_test tests/title_shadow_test.cpp)
target_link_libraries(dgf_title_shadow_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_title_shadow_test COMMAND dgf_title_shadow_test)
add_executable(dgf_menu_key_pad_test tests/menu_key_pad_test.cpp)
target_link_libraries(dgf_menu_key_pad_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_menu_key_pad_test COMMAND dgf_menu_key_pad_test)
add_executable(dgf_diagram_leg_test tests/diagram_leg_test.cpp)
target_link_libraries(dgf_diagram_leg_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_diagram_leg_test COMMAND dgf_diagram_leg_test)
# Which replay rig the first arrival of every route of every diagram uses (tools/stop_rows.cpp, for choosing the station-result captures of the original).
add_executable(dgf_stop_rows tools/stop_rows.cpp)
target_link_libraries(dgf_stop_rows PRIVATE dgf_gamelogic)
add_executable(dgf_loot_train_model_test tests/loot_train_model_test.cpp)
target_link_libraries(dgf_loot_train_model_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_loot_train_model_test COMMAND dgf_loot_train_model_test)
add_executable(dgf_menu_alias_atlas_test tests/menu_alias_atlas_test.cpp)
target_link_libraries(dgf_menu_alias_atlas_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_menu_alias_atlas_test COMMAND dgf_menu_alias_atlas_test)


add_executable(dgf_camerasp_test tests/camerasp_test.cpp)
target_link_libraries(dgf_camerasp_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_camerasp_test COMMAND dgf_camerasp_test)

add_executable(dgf_kirastar_test tests/kirastar_test.cpp)
target_link_libraries(dgf_kirastar_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_kirastar_test COMMAND dgf_kirastar_test)

add_executable(dgf_life_test tests/life_test.cpp)
target_link_libraries(dgf_life_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_life_test COMMAND dgf_life_test)

add_executable(dgf_gameitem_test tests/gameitem_test.cpp)
target_link_libraries(dgf_gameitem_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gameitem_test COMMAND dgf_gameitem_test)

add_executable(dgf_item_system_test tests/item_system_test.cpp)
target_link_libraries(dgf_item_system_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_item_system_test COMMAND dgf_item_system_test)

add_executable(dgf_chainscore_test tests/chainscore_test.cpp)
target_link_libraries(dgf_chainscore_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_chainscore_test COMMAND dgf_chainscore_test)

add_executable(dgf_stop_inject_gsflag_test tests/stop_inject_gsflag_test.cpp)
target_link_libraries(dgf_stop_inject_gsflag_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_stop_inject_gsflag_test COMMAND dgf_stop_inject_gsflag_test)

add_executable(dgf_atc_reverse_test tests/atc_reverse_test.cpp)
target_link_libraries(dgf_atc_reverse_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_atc_reverse_test COMMAND dgf_atc_reverse_test)


add_executable(dgf_scene_light_test tests/scene_light_test.cpp)
target_link_libraries(dgf_scene_light_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_scene_light_test COMMAND dgf_scene_light_test)

# BgRend sky path: texture ids, the three DALModelAdd commands, roty, the far-BG crossfade (2026-10-17)
add_executable(dgf_bg_sky_test tests/bg_sky_test.cpp)
target_link_libraries(dgf_bg_sky_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_bg_sky_test COMMAND dgf_bg_sky_test)
add_executable(dgf_world_light_test tests/world_light_test.cpp)
target_link_libraries(dgf_world_light_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_world_light_test COMMAND dgf_world_light_test)
add_executable(dgf_area_objects_test tests/area_objects_test.cpp)
target_link_libraries(dgf_area_objects_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_area_objects_test COMMAND dgf_area_objects_test)
add_executable(dgf_pack_swap_anchor_test tests/pack_swap_anchor_test.cpp)
target_link_libraries(dgf_pack_swap_anchor_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_pack_swap_anchor_test COMMAND dgf_pack_swap_anchor_test)
add_executable(dgf_run_init_pack_test tests/run_init_pack_test.cpp)
target_link_libraries(dgf_run_init_pack_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_run_init_pack_test COMMAND dgf_run_init_pack_test)
add_executable(dgf_rail_select_test tests/rail_select_test.cpp)
target_link_libraries(dgf_rail_select_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_rail_select_test COMMAND dgf_rail_select_test)
add_executable(dgf_scene_camera_test tests/scene_camera_test.cpp)
target_link_libraries(dgf_scene_camera_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_scene_camera_test COMMAND dgf_scene_camera_test)
add_executable(dgf_cab_camera_test tests/cab_camera_test.cpp)
target_link_libraries(dgf_cab_camera_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_cab_camera_test COMMAND dgf_cab_camera_test)

function(gfx_fp_flags tgt)
    target_compile_options(${tgt} PRIVATE -fno-fast-math -frounding-math -ffp-contract=off)
endfunction()

# L0 byte-exact math port (GFX port: sceVu0* + ALVector/ALMatrix core ops).
add_executable(dgf_gfx_math_test tests/gfx_math_test.cpp)
gfx_fp_flags(dgf_gfx_math_test)
target_link_libraries(dgf_gfx_math_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_math_test COMMAND dgf_gfx_math_test)
add_executable(dgf_set_camera_lib_test tests/set_camera_lib_test.cpp)
gfx_fp_flags(dgf_set_camera_lib_test)
target_link_libraries(dgf_set_camera_lib_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_set_camera_lib_test COMMAND dgf_set_camera_lib_test)
# L1 default-shader subsystem port (GFX port: ALDefaultShaderImpGLES byte-exact
# GLSL streams + 576-slot variant selection + MakeShader GL sequence).
add_executable(dgf_gfx_shader_test tests/gfx_shader_data_test.cpp)
gfx_fp_flags(dgf_gfx_shader_test)
add_test(NAME dgf_gfx_shader_test COMMAND dgf_gfx_shader_test)
# L2 shader-program wiring (GFX port: ALShaderProgram cache + SetupShader 0x3e
# draw-path seam driving the L1 ported default shaders).
add_executable(dgf_gfx_shader_program_test tests/gfx_shader_program_test.cpp)
gfx_fp_flags(dgf_gfx_shader_program_test)
add_test(NAME dgf_gfx_shader_program_test COMMAND dgf_gfx_shader_program_test)
# L2 material draw-packet producer (GFX port: ALMaterialImpGLES UseAll 0x386680
# emission order + 0x3f SetTest key + 0x40 SetBlend + ApplyEtc cull).
add_executable(dgf_gfx_material_test tests/gfx_material_test.cpp)
gfx_fp_flags(dgf_gfx_material_test)
target_link_libraries(dgf_gfx_material_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_material_test COMMAND dgf_gfx_material_test)
# L2 shader-index encoder (GFX port: ALDefaultShaderImpGLES::GetShaderIndex
# 0x38fffc - the 576-domain (vertex, fragment) variant index axis derivation
# over material + vertex-list state, folded through the L1 7-axis helper).
add_executable(dgf_gfx_getshaderindex_test tests/gfx_getshaderindex_test.cpp)
gfx_fp_flags(dgf_gfx_getshaderindex_test)
add_test(NAME dgf_gfx_getshaderindex_test COMMAND dgf_gfx_getshaderindex_test)
# L3 draw-packet port (GFX port: DrawMain pass order + ExecPacketMain dispatch).
add_executable(dgf_gfx_drawlist_test tests/gfx_drawlist_test.cpp)
gfx_fp_flags(dgf_gfx_drawlist_test)
add_test(NAME dgf_gfx_drawlist_test COMMAND dgf_gfx_drawlist_test)
# L1 scene-pass producer port (GFX port: ALScreenImp::DrawMain pass order +
# DrawSort merge-sort + the priority-list main draw loop).
add_executable(dgf_gfx_scene_test tests/gfx_scene_test.cpp src/graphics/scene_drawsort.cpp)
gfx_fp_flags(dgf_gfx_scene_test)
add_test(NAME dgf_gfx_scene_test COMMAND dgf_gfx_scene_test)
# L1->L3 integration (GFX port: scene DrawMain dispatch -> Recorder -> Executor).
add_executable(dgf_gfx_scene_integration_test tests/gfx_scene_integration_test.cpp src/graphics/scene_drawsort.cpp)
gfx_fp_flags(dgf_gfx_scene_integration_test)
add_test(NAME dgf_gfx_scene_integration_test COMMAND dgf_gfx_scene_integration_test)
# L5 camera / window-view port (GFX port: the H_WIN+0x14 camera block +
# WinSetViewXYZ 0x196724 basis build + the WinUpdateView view materializer
# sceVu0CameraMatrix arg order).
add_executable(dgf_gfx_camera_test tests/gfx_camera_test.cpp)
gfx_fp_flags(dgf_gfx_camera_test)
add_test(NAME dgf_gfx_camera_test COMMAND dgf_gfx_camera_test)
# GameViewProc CANT step port (stepGameViewCant, 0x1dc5a6-0x1dcdd8: the
# CANT02/CANT1 dispatch, the shared EMA, the WinSetViewXYZ emit, the
# PAUSE-gated _addviewcant roll) + the clean->native viewType mapping.
add_executable(dgf_game_view_cant_test tests/game_view_cant_test.cpp)
gfx_fp_flags(dgf_game_view_cant_test)
target_link_libraries(dgf_game_view_cant_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_game_view_cant_test COMMAND dgf_game_view_cant_test)
# The audit pins of the cab roll (DGF_VCANT_PIN = _ViewCant, DGF_COMP_PIN = comp_addviewcant of the compared original frame; default off, the moving-frame camera audit).
add_executable(dgf_cam_pin_test tests/cam_pin_test.cpp)
gfx_fp_flags(dgf_cam_pin_test)
target_link_libraries(dgf_cam_pin_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_cam_pin_test COMMAND dgf_cam_pin_test)

# DGF_LEVER_REPLAY (natural-drive census): the original's lever log replayed tick by tick (src/gamelogic/lever_replay.h)
add_executable(dgf_lever_replay_test tests/lever_replay_test.cpp)
target_include_directories(dgf_lever_replay_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME dgf_lever_replay_test COMMAND dgf_lever_replay_test)

add_executable(dgf_intro_sway_test tests/intro_sway_test.cpp)
gfx_fp_flags(dgf_intro_sway_test)
target_link_libraries(dgf_intro_sway_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_intro_sway_test COMMAND dgf_intro_sway_test)
# the original's cab camera chain (WinSetViewXYZ -> SetAfterUpdateFunc -> ALCameraImpGLES::Use -> Mul44_34) against 40 recorded frames, bit for bit
add_executable(dgf_al_camera_chain_test tests/al_camera_chain_test.cpp)
gfx_fp_flags(dgf_al_camera_chain_test)
target_link_libraries(dgf_al_camera_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_al_camera_chain_test COMMAND dgf_al_camera_chain_test)
# the two-point camera of the exterior / special views (GameViewUpdate 0x1ddaa4, setRouteposToCamera 0x1de05c; near plane by ViewType, SetAfterUpdateFunc 0x19e74c)
add_executable(dgf_view_chain_test tests/view_chain_test.cpp)
gfx_fp_flags(dgf_view_chain_test)
target_link_libraries(dgf_view_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_view_chain_test COMMAND dgf_view_chain_test)
# The overhead-wire strips (trRilRendWall2) down to the direct draw's uMVPMatrix / uColor.a and the merged strips' baked vertices, against 9 frame-synchronous frames of the original
# (tests/wall_strip_chain_data.h, cut by tools/lane/dsd_wire_lab.cpp).
add_executable(dgf_wall_strip_chain_test tests/wall_strip_chain_test.cpp)
gfx_fp_flags(dgf_wall_strip_chain_test)
target_link_libraries(dgf_wall_strip_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_wall_strip_chain_test COMMAND dgf_wall_strip_chain_test)

# The car chain of the other trains (src/graphics/train_chain.h) against car-part draws of the original's Osaka 32 start frame
# (tests/train_chain_data.h, cut by tools/lane/mk_train_chain_data.py): the uMVPMatrix of every part bit for bit.
add_executable(dgf_train_chain_test tests/train_chain_test.cpp)
gfx_fp_flags(dgf_train_chain_test)
target_link_libraries(dgf_train_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_train_chain_test COMMAND dgf_train_chain_test)
# The light-slot (lamp glare) node of the other trains (trainLampNode: __settrainattr objTransAbs + _lightscale objScaleAbs under the body object, __rendobj Decompose, the scaled DAL node) against the
# lamp-glare draws of the original's Osaka 32 start frame (tests/train_lamp_chain_data.h, cut by tools/lane/mk_lamp_chain_data.py): the uMVPMatrix of every glare list bit for bit.
add_executable(dgf_train_lamp_chain_test tests/train_lamp_chain_test.cpp)
gfx_fp_flags(dgf_train_lamp_chain_test)
target_link_libraries(dgf_train_lamp_chain_test PRIVATE dgf_gamelogic)
target_compile_definitions(dgf_train_lamp_chain_test PRIVATE DGF_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME dgf_train_lamp_chain_test COMMAND dgf_train_lamp_chain_test)
# The sky dome and the BG rings (BgRend 0x1a53b4: DAL node (0, -15, 0) + AssignEulerZXY, the main camera's VP, the .ams law) down to the direct draw's uMVPMatrix, against 40 recorded frames
# (tests/sky_chain_data.h, cut by tools/lane/mk_sky_chain_data.py). Also pins the ALVectorImp::Dot accumulate order (x, y, z) through ALMatrixImp::LookAt's translation column.
add_executable(dgf_sky_chain_test tests/sky_chain_test.cpp)
gfx_fp_flags(dgf_sky_chain_test)
target_link_libraries(dgf_sky_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sky_chain_test COMMAND dgf_sky_chain_test)
# the oki .ams position law (ConvIndexBlock 0x3924c0: boundsF[3] * 1/32767) and the DrawBind world bake of the integers (src/graphics/oki_bake.h) against vertices of the original's merged
# world buffer (tests/oki_bake_data.h, cut by tools/lane/mk_oki_bake_data.py), bit for bit
add_executable(dgf_oki_bake_test tests/oki_bake_test.cpp)
gfx_fp_flags(dgf_oki_bake_test)
target_link_libraries(dgf_oki_bake_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_oki_bake_test COMMAND dgf_oki_bake_test)
# the track's authored models (trRilRendRail / trRilRendRailSub instances: node matrix = AssignQuat [* ScalingMV] + rel, then the same DrawBind bake) against vertices of the original's merged
# world buffer (tests/rail_bake_data.h, cut by tools/lane/mk_rail_bake_data.py), bit for bit
add_executable(dgf_rail_bake_test tests/rail_bake_test.cpp)
gfx_fp_flags(dgf_rail_bake_test)
target_link_libraries(dgf_rail_bake_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_rail_bake_test COMMAND dgf_rail_bake_test)
# the original's per-model frustum test (ALModelDrawGLES::Draw 0x392240 -> ALCameraImp::CheckVisibilityState 0x329478, the plane constants of CalcProjection 0x328790; src/graphics/model_cull.h)
add_executable(dgf_model_cull_test tests/model_cull_test.cpp)
gfx_fp_flags(dgf_model_cull_test)
target_link_libraries(dgf_model_cull_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_model_cull_test COMMAND dgf_model_cull_test)
# the emission history behind DGF_RAIL_LAG (src/render/rail_lag.h): distinct sim states only, lagged lookup, parse of the lag list
add_executable(dgf_rail_lag_test tests/rail_lag_test.cpp)
gfx_fp_flags(dgf_rail_lag_test)
target_link_libraries(dgf_rail_lag_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_rail_lag_test COMMAND dgf_rail_lag_test)
# the distance-faded oki objects (trRilRendOki's exact fade, the unbaked direct draw's uMVPMatrix = VP * A * L, src/graphics/oki_direct.h) against recorded direct draws of the original
# (tests/oki_direct_data.h, cut by tools/lane/mk_oki_direct_data.py), bit for bit
add_executable(dgf_oki_direct_test tests/oki_direct_test.cpp)
gfx_fp_flags(dgf_oki_direct_test)
target_link_libraries(dgf_oki_direct_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_oki_direct_test COMMAND dgf_oki_direct_test)
# the rotated 2D sprite's uMVPMatrix + object-local quad (src/render/sprite_rot_matrix.h, the speedometer needle / ATC marker) against seven recorded draws of the original
# (tests/sprite_rot_matrix_data.h, cut by tools/lane/mk_sprite_rot_data.py), bit for bit
add_executable(dgf_sprite_rot_matrix_test tests/sprite_rot_matrix_test.cpp)
gfx_fp_flags(dgf_sprite_rot_matrix_test)
target_link_libraries(dgf_sprite_rot_matrix_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sprite_rot_matrix_test COMMAND dgf_sprite_rot_matrix_test)
# the sun / moon flare objects as direct draws (src/graphics/sun_flare_chain.h: VP * A * L on the raw s16 positions) against the old world-space billboard, to a fraction of a pixel
add_executable(dgf_sun_flare_chain_test tests/sun_flare_chain_test.cpp)
gfx_fp_flags(dgf_sun_flare_chain_test)
target_link_libraries(dgf_sun_flare_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sun_flare_chain_test COMMAND dgf_sun_flare_chain_test)
# the rain / fog particle objects of DispFallRain (src/graphics/rain_chain.h node chain, src/render/weather.h spawn handlers) against the nine recorded draws of the Osaka 32 start frame
# (tests/rain_chain_data.h, cut by tools/lane/mk_rain_chain_data.py)
add_executable(dgf_rain_chain_test tests/rain_chain_test.cpp)
gfx_fp_flags(dgf_rain_chain_test)
target_link_libraries(dgf_rain_chain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_rain_chain_test COMMAND dgf_rain_chain_test)
# GameViewProc's cab sway oscillators and _addviewcant replayed bit for bit against the ORIGINAL's per-logic-frame registers (frame gate timeline of tools/lane/orig_cam_sync.sh,
# tests/cam_timeline_replay_data.h: Chuo 13, 937 frames at 0 .. 66 km/h).
add_executable(dgf_cam_timeline_replay_test tests/cam_timeline_replay_test.cpp)
gfx_fp_flags(dgf_cam_timeline_replay_test)
target_link_libraries(dgf_cam_timeline_replay_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_cam_timeline_replay_test COMMAND dgf_cam_timeline_replay_test)
# _addviewcant (0x1dc030) replayed against the ORIGINAL's own frames (probe CAM=1 excerpt in tests/addviewcant_replay_data.h; argv[1] = a full probe CSV).
add_executable(dgf_addviewcant_replay_test tests/addviewcant_replay_test.cpp)
gfx_fp_flags(dgf_addviewcant_replay_test)
target_link_libraries(dgf_addviewcant_replay_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_addviewcant_replay_test COMMAND dgf_addviewcant_replay_test)
# L2->L3 integration (GFX port: ALTexture producer -> Executor, ARM-exact seam).
add_executable(dgf_gfx_integration_test tests/gfx_integration_test.cpp)
gfx_fp_flags(dgf_gfx_integration_test)
add_test(NAME dgf_gfx_integration_test COMMAND dgf_gfx_integration_test)
# Verification harness (GFX port §1A: canonical GL-trace equality — SHA-256 +
# canonical format + pipeline determinism + planted-divergence; trace_diff.py
# cross-check).
add_executable(dgf_gfx_gltrace_test tests/gfx_gltrace_test.cpp src/graphics/scene_drawsort.cpp)
gfx_fp_flags(dgf_gfx_gltrace_test)
target_compile_definitions(dgf_gfx_gltrace_test PRIVATE GFX_TRACE_DIFF_PY="${CMAKE_SOURCE_DIR}/tools/trace_diff.py")
add_test(NAME dgf_gfx_gltrace_test COMMAND dgf_gfx_gltrace_test)
# L4 model-command queue port (GFX port: DALModelCommand 84-byte layout +
# DALModelAdd deferred model-draw queue — the seam the L4 scene emitters feed).
add_executable(dgf_gfx_model_cmd_test tests/gfx_model_cmd_test.cpp)
gfx_fp_flags(dgf_gfx_model_cmd_test)
add_test(NAME dgf_gfx_model_cmd_test COMMAND dgf_gfx_model_cmd_test)
# L4 object-command queue port (GFX port: DALObjectCommand 112-byte layout +
# DALObjectAdd deferred object-draw queue — the seam the L4 object producers
# (__rendobj) feed and DALObjectExecCommand consumes).
add_executable(dgf_gfx_object_cmd_test tests/gfx_object_cmd_test.cpp)
gfx_fp_flags(dgf_gfx_object_cmd_test)
add_test(NAME dgf_gfx_object_cmd_test COMMAND dgf_gfx_object_cmd_test)
# L4 object-command CONSUMER port (GFX port: DALObjectExecCommand 0x19a454 —
# the draw-thread consumer that walks the DALObjectCommand list and drives each
# command through the retained-mode scene graph, then clears the list).
add_executable(dgf_gfx_object_exec_test tests/gfx_object_exec_test.cpp)
gfx_fp_flags(dgf_gfx_object_exec_test)
add_test(NAME dgf_gfx_object_exec_test COMMAND dgf_gfx_object_exec_test)
# L4 _objctl per-object control-struct port (GFX port: the 0x130-byte struct
# the L4 train-object producer chain operates on; __procobjectall 0x20174c
# steps objctl..obj_end by 0x130 — the layout + stride are byte-exact).
add_executable(dgf_gfx_train_objctl_test tests/gfx_train_objctl_test.cpp)
gfx_fp_flags(dgf_gfx_train_objctl_test)
add_test(NAME dgf_gfx_train_objctl_test COMMAND dgf_gfx_train_objctl_test)
# L4 _objctl world-matrix compute + frustum cull port (GFX port: objCalcCoord
# 0x200ff0 + __calccoord 0x200878 — the local/world matrix build, the computedFlag
# bit gates, the screen-bbox clamp, the PdbCheckBound cull).
add_executable(dgf_gfx_train_objcalc_test tests/gfx_train_objcalc_test.cpp)
gfx_fp_flags(dgf_gfx_train_objcalc_test)
target_link_libraries(dgf_gfx_train_objcalc_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_train_objcalc_test COMMAND dgf_gfx_train_objcalc_test)
# L4 seam runtime definitions (GFX port: the bindable slots for wgpGetCamera /
# pdbCheckBound / resolveObj / resolveSubArray — C++17 inline-variable slots,
# the documented fallbacks, and the Bind* dispatch).
add_executable(dgf_gfx_train_seams_test tests/gfx_train_seams_test.cpp)
gfx_fp_flags(dgf_gfx_train_seams_test)
add_test(NAME dgf_gfx_train_seams_test COMMAND dgf_gfx_train_seams_test)
# L4 per-object render-command producer port (GFX port: __rendobj @ 0x201478 —
# the cull gate, the Pdb side-effect bits 21/20/19/18 + the ×0.25 colour
# scale, the WinSetDBBaseColor/WinSetSpecularS gates, the objectId/subHandle
# command branches, the full command wiring, and the pool slot tokens).
add_executable(dgf_gfx_train_rendobj_test tests/gfx_train_rendobj_test.cpp)
gfx_fp_flags(dgf_gfx_train_rendobj_test)
target_link_libraries(dgf_gfx_train_rendobj_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_train_rendobj_test COMMAND dgf_gfx_train_rendobj_test)
add_executable(dgf_gfx_station_int_test tests/gfx_station_int_test.cpp)
gfx_fp_flags(dgf_gfx_station_int_test)
target_link_libraries(dgf_gfx_station_int_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_station_int_test COMMAND dgf_gfx_station_int_test)
add_executable(dgf_gfx_conductor_ui_test tests/gfx_conductor_ui_test.cpp)
gfx_fp_flags(dgf_gfx_conductor_ui_test)
target_link_libraries(dgf_gfx_conductor_ui_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_conductor_ui_test COMMAND dgf_gfx_conductor_ui_test)
add_executable(dgf_gfx_sprite_layer_test tests/gfx_sprite_layer_test.cpp)
gfx_fp_flags(dgf_gfx_sprite_layer_test)
target_link_libraries(dgf_gfx_sprite_layer_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sprite_layer_test COMMAND dgf_gfx_sprite_layer_test)
add_executable(dgf_gfx_sprite_drain_test tests/gfx_sprite_drain_test.cpp)
gfx_fp_flags(dgf_gfx_sprite_drain_test)
target_link_libraries(dgf_gfx_sprite_drain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sprite_drain_test COMMAND dgf_gfx_sprite_drain_test)
add_executable(dgf_gfx_sprite_batch_test tests/gfx_sprite_batch_test.cpp)
gfx_fp_flags(dgf_gfx_sprite_batch_test)
target_link_libraries(dgf_gfx_sprite_batch_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sprite_batch_test COMMAND dgf_gfx_sprite_batch_test)
add_executable(dgf_gfx_sprite_pipeline_test tests/gfx_sprite_pipeline_test.cpp)
gfx_fp_flags(dgf_gfx_sprite_pipeline_test)
target_link_libraries(dgf_gfx_sprite_pipeline_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sprite_pipeline_test COMMAND dgf_gfx_sprite_pipeline_test)
add_executable(dgf_gfx_conductor_hud_bind_test tests/gfx_conductor_hud_bind_test.cpp)
gfx_fp_flags(dgf_gfx_conductor_hud_bind_test)
target_link_libraries(dgf_gfx_conductor_hud_bind_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_conductor_hud_bind_test COMMAND dgf_gfx_conductor_hud_bind_test)
add_executable(dgf_gfx_attach_contract_test tests/gfx_attach_contract_test.cpp)
gfx_fp_flags(dgf_gfx_attach_contract_test)
target_link_libraries(dgf_gfx_attach_contract_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_attach_contract_test COMMAND dgf_gfx_attach_contract_test)
add_executable(dgf_gfx_pad_prompt_test tests/gfx_pad_prompt_test.cpp)
gfx_fp_flags(dgf_gfx_pad_prompt_test)
target_link_libraries(dgf_gfx_pad_prompt_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_pad_prompt_test COMMAND dgf_gfx_pad_prompt_test)
add_executable(dgf_gfx_com_mem_textures_test tests/gfx_com_mem_textures_test.cpp)
gfx_fp_flags(dgf_gfx_com_mem_textures_test)
target_link_libraries(dgf_gfx_com_mem_textures_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_com_mem_textures_test COMMAND dgf_gfx_com_mem_textures_test)
add_executable(dgf_explain_msg_prev_frame_test tests/explain_msg_prev_frame_test.cpp)
gfx_fp_flags(dgf_explain_msg_prev_frame_test)
target_link_libraries(dgf_explain_msg_prev_frame_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_explain_msg_prev_frame_test COMMAND dgf_explain_msg_prev_frame_test)
add_executable(dgf_load_put_test tests/load_put_test.cpp)
gfx_fp_flags(dgf_load_put_test)
target_link_libraries(dgf_load_put_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_load_put_test COMMAND dgf_load_put_test)
add_executable(dgf_menu_task_test tests/menu_task_test.cpp)
gfx_fp_flags(dgf_menu_task_test)
target_link_libraries(dgf_menu_task_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_menu_task_test COMMAND dgf_menu_task_test)
add_executable(dgf_intro_menu_test tests/intro_menu_test.cpp)
gfx_fp_flags(dgf_intro_menu_test)
target_link_libraries(dgf_intro_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_intro_menu_test COMMAND dgf_intro_menu_test)
# The Options sub pages (MMenu types 5 .. 8): _putmenuopen2 and the __MM_menuselready hub of the original
add_executable(dgf_option_page_test tests/option_page_test.cpp)
gfx_fp_flags(dgf_option_page_test)
target_link_libraries(dgf_option_page_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_option_page_test COMMAND dgf_option_page_test)
# The Default initialize dialog of the Options list (default_choice 0x1eff08, mn_inCircleMenu 0x1f2150, procChoiceMenu 0x1a9d4c)
add_executable(dgf_option_default_dialog_test tests/option_default_dialog_test.cpp)
gfx_fp_flags(dgf_option_default_dialog_test)
target_link_libraries(dgf_option_default_dialog_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_option_default_dialog_test COMMAND dgf_option_default_dialog_test)
# The priced rows' dialogs (trainbuyq_choice 0x1f0118, trainbuy_choice 0x1f0064: mn_inCircleMenu rows 0 / 1 / 2 with the counter groups, __put_credit 0x1f1f20, __show's pulse)
add_executable(dgf_buy_dialog_test tests/buy_dialog_test.cpp)
gfx_fp_flags(dgf_buy_dialog_test)
target_link_libraries(dgf_buy_dialog_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_buy_dialog_test COMMAND dgf_buy_dialog_test)
# The open state of the menu lists (_putmenuopen0 0x21ed78): rand() sequence, the arrows' random start, Allmenu_Arrow_Stmove, the 0x15 calls
add_executable(dgf_list_open_test tests/list_open_test.cpp)
gfx_fp_flags(dgf_list_open_test)
target_link_libraries(dgf_list_open_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_list_open_test COMMAND dgf_list_open_test)
add_executable(dgf_credit_test tests/credit_test.cpp)
gfx_fp_flags(dgf_credit_test)
target_link_libraries(dgf_credit_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_credit_test COMMAND dgf_credit_test)
add_executable(dgf_replay_menu_test tests/replay_menu_test.cpp)
gfx_fp_flags(dgf_replay_menu_test)
target_link_libraries(dgf_replay_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_replay_menu_test COMMAND dgf_replay_menu_test)
add_executable(dgf_model_menu_test tests/model_menu_test.cpp)
gfx_fp_flags(dgf_model_menu_test)
target_link_libraries(dgf_model_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_model_menu_test COMMAND dgf_model_menu_test)
add_executable(dgf_grade_stage_test tests/grade_stage_test.cpp)
gfx_fp_flags(dgf_grade_stage_test)
target_link_libraries(dgf_grade_stage_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_grade_stage_test COMMAND dgf_grade_stage_test)
add_executable(dgf_photo_menu_test tests/photo_menu_test.cpp)
gfx_fp_flags(dgf_photo_menu_test)
target_link_libraries(dgf_photo_menu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_photo_menu_test COMMAND dgf_photo_menu_test)
# Entry menu-sprite producer port (GFX port: Entry_Shadow 0x21f848 — the
# shadow sprite entry: the (p3+4)-th _spmanage word -> entrySprShade claim ->
# p4[p2] store -> shadeAlpha(sh, p5, p5/p6) ramp).
add_executable(dgf_gfx_entry_sprites_test tests/gfx_entry_sprites_test.cpp)
gfx_fp_flags(dgf_gfx_entry_sprites_test)
target_link_libraries(dgf_gfx_entry_sprites_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_entry_sprites_test COMMAND dgf_gfx_entry_sprites_test)
# Leaf-menu sprite producers (Exam / Model / Photo / Intro): the no-op stubs in
# native_ports.h are forwarders to the byte-exact impls in
# graphics/entry_leaf_sprites.h. Locks the attach-block / RegSprite /
# setSprAttach law per leaf + the forwarder wiring (nativeGameSession()).
add_executable(dgf_leaf_menu_sprites_test tests/leaf_menu_sprites_test.cpp)
gfx_fp_flags(dgf_leaf_menu_sprites_test)
target_link_libraries(dgf_leaf_menu_sprites_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_leaf_menu_sprites_test COMMAND dgf_leaf_menu_sprites_test)
# Grade per-station result + grade-stage HUD port (GFX port: stageInfoResult
# 0x1c4108 + procGradeStg 0x1c50c8 — the no-op placeholders in native_ports.h
# were removed and replaced by these definitions in grade_stage_proc.h).
add_executable(dgf_gfx_grade_stage_proc_test tests/gfx_grade_stage_test.cpp)
gfx_fp_flags(dgf_gfx_grade_stage_proc_test)
target_link_libraries(dgf_gfx_grade_stage_proc_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_grade_stage_proc_test COMMAND dgf_gfx_grade_stage_proc_test)
# The station-result walk's grade stage, literal (initGradeStg 0x1c4318 / procGradeStg 0x1c50c8 in grade_stage_init.h).
add_executable(dgf_grade_stage_literal_test tests/grade_stage_literal_test.cpp)
gfx_fp_flags(dgf_grade_stage_literal_test)
target_link_libraries(dgf_grade_stage_literal_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_grade_stage_literal_test COMMAND dgf_grade_stage_literal_test)

add_executable(dgf_gfx_pdb_variants_test tests/gfx_pdb_variants_test.cpp)
gfx_fp_flags(dgf_gfx_pdb_variants_test)
target_link_libraries(dgf_gfx_pdb_variants_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_pdb_variants_test COMMAND dgf_gfx_pdb_variants_test)

add_executable(dgf_gfx_tdb_tex_test tests/gfx_tdb_tex_test.cpp)
gfx_fp_flags(dgf_gfx_tdb_tex_test)
target_link_libraries(dgf_gfx_tdb_tex_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_tdb_tex_test COMMAND dgf_gfx_tdb_tex_test)

add_executable(dgf_disptrain_test tests/disptrain_test.cpp)
target_link_libraries(dgf_disptrain_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_disptrain_test COMMAND dgf_disptrain_test)
# L4 track (rail) emitter port (GFX port: trRilRendRail @ 0x205de4 — LOD
# tier selection, run-merging, byte-offset model index, Z-scale, flags).
add_executable(dgf_gfx_track_render_test tests/gfx_track_render_test.cpp)
target_include_directories(dgf_gfx_track_render_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
gfx_fp_flags(dgf_gfx_track_render_test)
add_test(NAME dgf_gfx_track_render_test COMMAND dgf_gfx_track_render_test)
# L4 sub-rail emitter port (GFX port: trRilRendRailSub @ 0x2063dc — per-rail
# LOD refinement + iter-0/remaining decrements, clamped run, cull, run-merge,
# near/far byte-offset model index (both far paths share block*8+6),
# partial/full Z-scale, end-tag tail).
add_executable(dgf_gfx_sub_rail_test tests/gfx_sub_rail_test.cpp)
gfx_fp_flags(dgf_gfx_sub_rail_test)
add_test(NAME dgf_gfx_sub_rail_test COMMAND dgf_gfx_sub_rail_test)

# Batch-1 GFX lock tests (the byte-exact impls in graphics/*.h). The
# native_ports.h forwarders are deferred where the seam/layout/signature
# adapters are not yet available (see the per-target notes); until then each
# header is exercised only by its lock test.
add_executable(dgf_gfx_draw_square_mask_test tests/draw_square_mask_test.cpp)
gfx_fp_flags(dgf_gfx_draw_square_mask_test)
target_link_libraries(dgf_gfx_draw_square_mask_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_draw_square_mask_test COMMAND dgf_gfx_draw_square_mask_test)
# MapFree (0x1ed761) map-teardown driver: the byte-exact impl + lock test in
# graphics/map_free.h; the forwarder is deferred (the seam signatures —
# freeChangeData(ViewChangeState&), WinClose/DenDisableSend — need explicit
# adapters; null-guard safety alone is not byte-exact).
add_executable(dgf_gfx_map_free_test tests/map_free_test.cpp)
gfx_fp_flags(dgf_gfx_map_free_test)
target_link_libraries(dgf_gfx_map_free_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_free_test COMMAND dgf_gfx_map_free_test)
# MapSet (0x1ed92d) map-commit sequence: the byte-exact impl + lock test in
# graphics/map_set.h; the forwarder is deferred (the MapEventRecord 8-byte
# pointer layout drifts eventGame to +0x08 vs the original's +0x04; needs a
# 32-bit-token/resolver seam).
add_executable(dgf_gfx_map_set_test tests/map_set_test.cpp)
gfx_fp_flags(dgf_gfx_map_set_test)
target_link_libraries(dgf_gfx_map_set_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_set_test COMMAND dgf_gfx_map_set_test)
# MapAnimMod (0x1ef051) per-record map-anim advance: the byte-exact impl +
# lock test in graphics/map_anim_mod.h; the forwarder is deferred (the
# 24-byte MAP_OKI_ANIM_TAG host-pointer layout vs the existing 16-byte
# MapOkiAnimTag 32-bit sequenceTable word needs a pointer-resolution seam).
add_executable(dgf_gfx_map_anim_mod_test tests/map_anim_mod_test.cpp)
gfx_fp_flags(dgf_gfx_map_anim_mod_test)
target_link_libraries(dgf_gfx_map_anim_mod_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_anim_mod_test COMMAND dgf_gfx_map_anim_mod_test)
# initRandomRand (0x1b1c8d) — a 2-byte `bx lr` no-op in the original; the
# lock test static_asserts the void(void) signature + checks no side effects.
add_executable(dgf_gfx_init_random_rand_test tests/init_random_rand_test.cpp)
gfx_fp_flags(dgf_gfx_init_random_rand_test)
target_link_libraries(dgf_gfx_init_random_rand_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_init_random_rand_test COMMAND dgf_gfx_init_random_rand_test)
# the process-wide glibc seed-1 stream (gamelogic/libc_rand.h) against the original's recorded draws of the departure-intro capture (the cab-sway trigger draws)
# getRandom under DGF_RAND_SHARED draws both rand() calls from the one libc stream (the natural-drive harness pin)
add_executable(dgf_get_random_shared_test tests/get_random_shared_test.cpp)
target_link_libraries(dgf_get_random_shared_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_get_random_shared_test COMMAND dgf_get_random_shared_test)
add_executable(dgf_libc_rand_stream_test tests/libc_rand_stream_test.cpp)
gfx_fp_flags(dgf_libc_rand_stream_test)
target_link_libraries(dgf_libc_rand_stream_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_libc_rand_stream_test COMMAND dgf_libc_rand_stream_test)
# MapInit (0x1ed219) map-initialization driver: the byte-exact impl + lock
# test in graphics/map_init.h (103 zero-stores in assembly order + the
# 21-call epilogue; 6 global mirrors + 19 sub-call seams). The forwarder is
# deferred (the 19 sub-call seams + 6 global mirrors need to be bound to the
# host's targets).
add_executable(dgf_gfx_map_init_test tests/map_init_test.cpp)
gfx_fp_flags(dgf_gfx_map_init_test)
target_link_libraries(dgf_gfx_map_init_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_init_test COMMAND dgf_gfx_map_init_test)
# PosToMapArea (0x209601) map-area lookup: the byte-exact impl + lock test in
# graphics/pos_to_map_area.h (returns the found record index as int32; the
# _MapHead seam + the 0.8f multiply + the int32 truncation + the walk).
# The forwarder is deferred (the _MapHead seam needs to be bound to the
# session mirror).
add_executable(dgf_gfx_pos_to_map_area_test tests/pos_to_map_area_test.cpp)
gfx_fp_flags(dgf_gfx_pos_to_map_area_test)
target_link_libraries(dgf_gfx_pos_to_map_area_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_pos_to_map_area_test COMMAND dgf_gfx_pos_to_map_area_test)
# Map_Cancel (0x1edc2d) map/anim-data cancellation driver: the byte-exact impl
# + lock test in graphics/map_cancel.h (1 function seam + 9 global-data seams;
# the _MapAnimModDatTag store is gated by BOTH *ReadAnimDataP!=0 AND p==0).
# The forwarder is deferred (the seams need to be bound to the host's targets).
add_executable(dgf_gfx_map_cancel_test tests/map_cancel_test.cpp)
gfx_fp_flags(dgf_gfx_map_cancel_test)
target_link_libraries(dgf_gfx_map_cancel_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_cancel_test COMMAND dgf_gfx_map_cancel_test)
# __maptxm (0x204d01) + __unmaptxm (0x204ccd) texture-directory map/unmap
# callbacks: the byte-exact impl + lock test in graphics/maptxm.h (3 function
# seams + 2 global-data seams; the unconditional WinAddTexFlushF tail for
# __maptxm, the state-only loop for __unmaptxm). The forwarders are deferred.
add_executable(dgf_gfx_maptxm_test tests/maptxm_test.cpp)
gfx_fp_flags(dgf_gfx_maptxm_test)
target_link_libraries(dgf_gfx_maptxm_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_maptxm_test COMMAND dgf_gfx_maptxm_test)
# Map_Free (0x1edc7d) map/anim-data free driver: the byte-exact impl + lock
# test in graphics/map_free_2.h (two-branch teardown: the p==0 branch's 2
# XfreeN + 10-field nulling + MapAar/MapTexList vtable destroys; the p!=0
# branch's 2 XfreeN on the NEXT slots + the ID nulling). 2 function seams +
# 18 global-slot seams. The forwarder is deferred (the seams need to be bound
# to the host's targets).
add_executable(dgf_gfx_map_free_2_test tests/map_free_2_test.cpp)
gfx_fp_flags(dgf_gfx_map_free_2_test)
target_link_libraries(dgf_gfx_map_free_2_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_free_2_test COMMAND dgf_gfx_map_free_2_test)
# clearFrameBufferRGB24 (0x1c2121) frame-buffer clear: the byte-exact impl +
# lock test in graphics/clear_framebuffer.h (XmallocAlign(0xa000,0,0x10) + the
# interleaved (R,G,B) fill over [0,0x7800) = 10240 pixels + the Xfree tail
# call). 2 function seams. The forwarder is deferred.
add_executable(dgf_gfx_clear_framebuffer_test tests/clear_framebuffer_test.cpp)
gfx_fp_flags(dgf_gfx_clear_framebuffer_test)
target_link_libraries(dgf_gfx_clear_framebuffer_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_clear_framebuffer_test COMMAND dgf_gfx_clear_framebuffer_test)
# ttClearFrameBuffer (0x1a2691) frame-buffer clear: the port in
# graphics/tt_clear_framebuffer.h (large-heap alloc + memset 0x80000 + free).
# Divergence: the port allocates 0x80000 (the full touched span) vs the
# original's 0x40000 (a buffer-overflow bug). 2 function seams.
add_executable(dgf_gfx_tt_clear_framebuffer_test tests/tt_clear_framebuffer_test.cpp)
gfx_fp_flags(dgf_gfx_tt_clear_framebuffer_test)
target_link_libraries(dgf_gfx_tt_clear_framebuffer_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_tt_clear_framebuffer_test COMMAND dgf_gfx_tt_clear_framebuffer_test)
# PdbRendModelWin (0x202f4c) seam test: verifies the bound seam is called
# with the correct args (map_anim_afae_model.h:119-122). 1 function seam.
add_executable(dgf_gfx_pdb_rend_model_win_test tests/pdb_rend_model_win_test.cpp)
gfx_fp_flags(dgf_gfx_pdb_rend_model_win_test)
target_link_libraries(dgf_gfx_pdb_rend_model_win_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_pdb_rend_model_win_test COMMAND dgf_gfx_pdb_rend_model_win_test)
# freeCarEventTbl (0x1e5959) car-event-table free: the byte-exact impl + lock
# test in graphics/free_car_event_tbl.h (4 XfreeN + 8 null stores in the
# original's address order — the ground-truth disasm shows 8 stores, not 9).
# 1 function seam + 8 global-data seams. The forwarder is deferred.
add_executable(dgf_gfx_free_car_event_tbl_test tests/free_car_event_tbl_test.cpp)
gfx_fp_flags(dgf_gfx_free_car_event_tbl_test)
target_link_libraries(dgf_gfx_free_car_event_tbl_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_free_car_event_tbl_test COMMAND dgf_gfx_free_car_event_tbl_test)
# setMapData (0x1ed7e9) map-data setter: the byte-exact impl + lock test in
# graphics/set_map_data.h (the ~15 sub-calls in the original's order + the
# _MapHead record-table walk: P[i].midpoint = P[i+1].lowerBound + the
# C-truncating ((P[i].upperBound - P[i+1].lowerBound)/2) via the exact ARM
# idiom (diff += diff lsr 31; asr 1) + the 0x1869f sentinel). 18 function
# seams + the global-data seams. The forwarder is deferred.
add_executable(dgf_gfx_set_map_data_test tests/set_map_data_test.cpp)
gfx_fp_flags(dgf_gfx_set_map_data_test)
target_link_libraries(dgf_gfx_set_map_data_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_set_map_data_test COMMAND dgf_gfx_set_map_data_test)
# title_flush/cursor_out/cursor_in/title_out/title_in (0x1e63bc/0x1e6468/
# 0x1e6564/0x1e6688/0x1e67dc) the title/cursor animation drivers: the byte-exact
# impls + lock test in graphics/title_cursor_anim.h. All five share ONE `frm`
# seam (32-bit base 0x6d7400) + the one2pi/sinf/SePlay function seams. The
# angle/alpha math is the exact ARM smull (multiply-high) + asr idiom (NOT the
# decompiler's fixed-point division). The forwarders are deferred.
add_executable(dgf_gfx_title_cursor_anim_test tests/title_cursor_anim_test.cpp)
gfx_fp_flags(dgf_gfx_title_cursor_anim_test)
target_link_libraries(dgf_gfx_title_cursor_anim_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_title_cursor_anim_test COMMAND dgf_gfx_title_cursor_anim_test)
# Map_Read (0x1edf9c) the map-file read driver: the byte-exact impl + lock test
# in graphics/map_read.h. 18 fn seams + a 15-word state block @ 0x6d8b00;
# bitwise-only (no FP math). Traps: the first-iteration leftover r6 store into
# MapAar + the P1/P2 literal-pool slot setup (0x6d8b14/0x6d8b08). Deferred.
add_executable(dgf_gfx_map_read_test tests/map_read_test.cpp)
gfx_fp_flags(dgf_gfx_map_read_test)
target_link_libraries(dgf_gfx_map_read_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_read_test COMMAND dgf_gfx_map_read_test)
# __rendobj (0x201478) the render-object driver + MapAnimModAll (0x1ef094) the
# all-stages map-animation modifier: byte-exact impls + lock tests in
# graphics/rendobj.h + graphics/map_anim_mod_all.h. rendobj: 14 fn seams + 1
# global byte; MapAnimModAll: 4 sub-calls (3 direct + 1 indirect tail) + the
# negative-offset record addressing. Deferred.
add_executable(dgf_gfx_rendobj_test tests/rendobj_test.cpp)
gfx_fp_flags(dgf_gfx_rendobj_test)
target_link_libraries(dgf_gfx_rendobj_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_rendobj_test COMMAND dgf_gfx_rendobj_test)
add_executable(dgf_gfx_map_anim_mod_all_test tests/map_anim_mod_all_test.cpp)
gfx_fp_flags(dgf_gfx_map_anim_mod_all_test)
target_link_libraries(dgf_gfx_map_anim_mod_all_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_anim_mod_all_test COMMAND dgf_gfx_map_anim_mod_all_test)
# Map_Change (0x1ee195) the map-stage change driver: the byte-exact impl + lock
# test in graphics/map_change.h. ~20 seam sites (the Map_Free(0) prologue seam
# 0x1edc7c BEFORE the 10x ALYield loop, the ALArchiveImp/ALTextureImp archive+
# tex loop, the Xcalloc/memcpy of ReadMapData, setMapData, the trEv/trSt table
# deletes). Traps: the +0x70 call receiver is tex->imp (T0+4), NOT the wrapper
# (a Ghidra disasm fetch misdecoded 0x1ee20e-0x1ee218). Bitwise-only. Deferred.
add_executable(dgf_gfx_map_change_test tests/map_change_test.cpp)
gfx_fp_flags(dgf_gfx_map_change_test)
target_link_libraries(dgf_gfx_map_change_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_map_change_test COMMAND dgf_gfx_map_change_test)
# sortPoly (0x1ae0d0) the polygon sort/draw driver: the byte-exact impl + lock
# test in graphics/sort_poly.h. 392 insns, HEAVY VFP (vcvt.f32.s32 + vmul +
# vmrs apsr,fpscr flag-sync + it-hi/it-ls clamps), 4 sub-calls (6 sites). Traps:
# d8={1/4096,1/4096} (NOT {0.25,0.25}), s18=8421505/2^30 (NOT 2/255), command
# base sp+0x28 (NOT sp+0x40); the 3-way record branch (skip / 4-color / 16-color)
# + the 9-vertex delta fixup; the 16-color path copies ALColor::White words
# verbatim; stale-byte carryover via the function-scope cmd slot; rec += 0x7c.
add_executable(dgf_gfx_sort_poly_test tests/sort_poly_test.cpp)
gfx_fp_flags(dgf_gfx_sort_poly_test)
target_link_libraries(dgf_gfx_sort_poly_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_sort_poly_test COMMAND dgf_gfx_sort_poly_test)
# L4 trRil rail-position samplers (GFX port: trRilPosToVector2 @ 0x207d80 +
# trRilPosToVector @ 0x205cf8 + kftoi @ 0x199ad8 — fast/normal/extrapolate
# branch selection, kftoi round-half-away index, FMA tail association, and the
# samplePosition limit=min(pointCount-1,span) from trRilRoutePosToVector).
add_executable(dgf_gfx_tril_sample_test tests/gfx_tril_sample_test.cpp)
gfx_fp_flags(dgf_gfx_tril_sample_test)
add_test(NAME dgf_gfx_tril_sample_test COMMAND dgf_gfx_tril_sample_test)
# L4 authored-model (TDB/PDB) renderer port (GFX port: TdbRendModel0 @ 0x196fb0
# + PdbRendModel0 @ 0x202490 — header-size compute, model-index, pass/window
# selection, WinAddDB2* variant; the raw-display-list seam).
add_executable(dgf_gfx_tdb_render_test tests/gfx_tdb_render_test.cpp)
gfx_fp_flags(dgf_gfx_tdb_render_test)
add_test(NAME dgf_gfx_tdb_render_test COMMAND dgf_gfx_tdb_render_test)

# L4 rendPdbDirectWithAttr (0x2056e4) dispatcher port (GFX port: the
# unconditional WinSetDBBaseAlphaF first call + the resolveWinGroup unbound
# early-return + the 15-way routing on loadVariant x flags {27,26,22,17,16} x
# (color3==128) to the 4 ported PdbRend variants + the 8 unported variant
# seams).
add_executable(dgf_gfx_pdb_direct_test tests/gfx_pdb_direct_test.cpp)
gfx_fp_flags(dgf_gfx_pdb_direct_test)
add_test(NAME dgf_gfx_pdb_direct_test COMMAND dgf_gfx_pdb_direct_test)

# Sight/marker dispatcher (trRilRendSight, 0x206f3c) port: the SIGHT_TAG
# walk with the RailSub/Wall2 dispatch (bit 14) and the bit-15 terminator.
add_executable(dgf_gfx_sight_render_test tests/gfx_sight_render_test.cpp)
gfx_fp_flags(dgf_gfx_sight_render_test)
add_test(NAME dgf_gfx_sight_render_test COMMAND dgf_gfx_sight_render_test)

# Wall (barrier) model-draw emitter port (GFX port: trRilRendWall2 @ 0x206b0c —
# the wall-model table hop, the near-cull + wall-display-limit fade, the
# segment orientation/position (parity flips the Z-vector, anchor always
# rail[i+1]), the Oki-model directory lookup, the bound cull, the DALModelAdd
# emit) + the bounded WALL2 dispatcher->queue->emitter integration. The live
# rend_map consumer is intentionally not wired (the SubRailTable high half is
# opaque).
add_executable(dgf_gfx_wall_render_test tests/gfx_wall_render_test.cpp)
gfx_fp_flags(dgf_gfx_wall_render_test)
add_test(NAME dgf_gfx_wall_render_test COMMAND dgf_gfx_wall_render_test)

# Oki (area object) renderer port (GFX port: trRilRendOki @ 0x206ff4 — the
# OKI_TAG chain walk, the idx/model cull checks (idx == 0x7fff, idx >= max,
# model < 0, model >= max), the wingroup selection (bit 12; ViewType == 4
# culls), the view-space transform (rel = pos - baseVector; viewPos = M *
# rel), the distance gate (x²+z², R_base = distArg*(700/1000), R = R_base *
# nearConst, cull if R2 < d2 or s3 < 128), the rotation matrix (m = unit,
# rotY), the animation (bits 9, 11), the emit/scroll selection (bits 13, 14),
# the EMIT_A and EMIT_B (base vs base + (animId << 3)), the EMIT_A
# special-case (base == 0x4328f8 && model == 0x12f: no emit), the flare walk
# (isFlare(idx) sets cmd.flag4C), and the scroll walk (walkScroll(idx)
# side-effect).
add_executable(dgf_gfx_oki_render_test tests/gfx_oki_test.cpp)
 target_link_libraries(dgf_gfx_oki_render_test PRIVATE dgf_gamelogic)
gfx_fp_flags(dgf_gfx_oki_render_test)
add_test(NAME dgf_gfx_oki_render_test COMMAND dgf_gfx_oki_render_test)

# L4 per-frame "other-train" dispatcher port (GFX port: procRilTrain @
# 0x1b588c — the 3-instance runState gate, the GameCondition bit-1 gate, the
# windowSetTrain args (speed * 1/9 * negTrainId, the two-multiply FMA order),
# the moveF handler dispatch by runState+2 (1-5 -> entries [3]-[7]), and the
# procTrainModel tail call).
add_executable(dgf_gfx_riltrain_test tests/gfx_riltrain_test.cpp)
gfx_fp_flags(dgf_gfx_riltrain_test)
add_test(NAME dgf_gfx_riltrain_test COMMAND dgf_gfx_riltrain_test)

# L5 train-window (UV-scroll) updater port (GFX port: windowSetTrain @
# 0x1b4520 — the per-car objctl UV offset update (speed + uv, or uv - speed
# when the flag < 1), the [0,1) wrap (if f <= 0.0, f += 1.0; if f >= 1.0,
# f -= 1.0), the objctlListBase null gate, the carCount gate, the 2-objctl
# pointer inner loop, and the multi-car fan-out).
add_executable(dgf_gfx_window_train_test tests/gfx_window_train_test.cpp)
gfx_fp_flags(dgf_gfx_window_train_test)
add_test(NAME dgf_gfx_window_train_test COMMAND dgf_gfx_window_train_test)
# L4 retained-mode draw family port (GFX port: DALSpriteDraw 0x19ccd8 — the
# per-object draw entry over the ALHashPool retained/use maps: the
# reuse-or-create decision, the use-count bump, and the SetScale/SetScreen/
# +0x88-flag/NodeDraw tail; the host resets the use-counts per frame).
add_executable(dgf_gfx_draw_family_test tests/gfx_draw_family_test.cpp)
gfx_fp_flags(dgf_gfx_draw_family_test)
add_test(NAME dgf_gfx_draw_family_test COMMAND dgf_gfx_draw_family_test)

# GL compile smoke test (GFX port: compile+link all 576 original shader
# variants in the REAL target GL — the desktop-GL "target context" proof the
# headless box cannot provide). Requires a live GL context (SDL2 + GL); build
# and run explicitly on a GL-capable machine (e.g. the RPi5):
#   cmake --build build --target dgf_gfx_gles_compile_check
#   DISPLAY=:0 ./build/dgf_gfx_gles_compile_check
# Not part of ctest (headless builds lack a display).
if(SDL2_FOUND AND OpenGL_FOUND)
    add_executable(dgf_menu_sprite_lifecycle_test tests/menu_sprite_lifecycle_test.cpp
                  src/platform/telemetry_arena.cpp)
    target_compile_definitions(dgf_menu_sprite_lifecycle_test PRIVATE DGF_HAS_SDL2)
    target_include_directories(dgf_menu_sprite_lifecycle_test PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(dgf_menu_sprite_lifecycle_test PRIVATE dgf_gamelogic ${SDL2_LIBRARIES} OpenGL::GL ${DGF_ATOMIC_LINK})
    add_test(NAME dgf_menu_sprite_lifecycle_test COMMAND dgf_menu_sprite_lifecycle_test)
    add_executable(dgf_menu_list_move_test tests/menu_list_move_test.cpp
                  src/platform/telemetry_arena.cpp)
    target_compile_definitions(dgf_menu_list_move_test PRIVATE DGF_HAS_SDL2)
    target_include_directories(dgf_menu_list_move_test PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(dgf_menu_list_move_test PRIVATE dgf_gamelogic ${SDL2_LIBRARIES} OpenGL::GL ${DGF_ATOMIC_LINK})
    add_test(NAME dgf_menu_list_move_test COMMAND dgf_menu_list_move_test)
    add_executable(dgf_textured_alpha_gl_test tests/textured_alpha_gl_test.cpp)
    target_include_directories(dgf_textured_alpha_gl_test PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(dgf_textured_alpha_gl_test PRIVATE ${SDL2_LIBRARIES} OpenGL::GL)
    set_target_properties(dgf_textured_alpha_gl_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
    add_executable(dgf_gfx_gles_compile_check tools/gfx_gles_compile_check.cpp)
    target_include_directories(dgf_gfx_gles_compile_check PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(dgf_gfx_gles_compile_check PRIVATE ${SDL2_LIBRARIES} OpenGL::GL)
    set_target_properties(dgf_gfx_gles_compile_check PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
# Standalone menu rendering harness (isolated from the full game executable).
#   cmake --build build --target dgf_menu_standalone
#   ./build/dgf_menu_standalone /path/to/Data 0 0 /tmp/menu.ppm
# Not part of ctest (needs a display/GL context).
if(SDL2_FOUND AND OpenGL_FOUND)
    # GLRenderer::onSwapBuffers calls dgfTelemetryArenaBase() (DGF_SHOT_MENU_TYPE), so link the real arena TU.
    add_executable(dgf_menu_standalone tools/menu_standalone.cpp
                   src/platform/telemetry_arena.cpp)
    target_compile_definitions(dgf_menu_standalone PRIVATE DGF_HAS_SDL2)
    target_include_directories(dgf_menu_standalone PRIVATE
        ${SDL2_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(dgf_menu_standalone PRIVATE
        dgf_gamelogic ${SDL2_LIBRARIES} OpenGL::GL ${DGF_ATOMIC_LINK})
    set_target_properties(dgf_menu_standalone PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

add_executable(dgf_area_object_visibility_test tests/area_object_visibility_test.cpp)
target_link_libraries(dgf_area_object_visibility_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_area_object_visibility_test COMMAND dgf_area_object_visibility_test)
# The in-run area-pack rule (assets/pack_select.h): Osaka 31 leg 2 (route 519, rail tag 7553) selects areapac13, the original's area.
add_executable(dgf_pack_select_test tests/pack_select_test.cpp)
target_link_libraries(dgf_pack_select_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_pack_select_test COMMAND dgf_pack_select_test)
# the sun flare veil stays in the HUD box drain (draw order: ghost sprites, then the veil)
add_executable(dgf_sun_flare_veil_order_test tests/sun_flare_veil_order_test.cpp)
target_link_libraries(dgf_sun_flare_veil_order_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sun_flare_veil_order_test COMMAND dgf_sun_flare_veil_order_test)
# the game2d HUD blobs are uploaded as the original's RGBA4444 (T8 blobs too: the navi signal lamp glow)
add_executable(dgf_game2d_convert_test tests/game2d_convert_test.cpp)
target_link_libraries(dgf_game2d_convert_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_game2d_convert_test COMMAND dgf_game2d_convert_test)
add_executable(dgf_sun_flare_run_test tests/sun_flare_run_test.cpp)
target_link_libraries(dgf_sun_flare_run_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sun_flare_run_test COMMAND dgf_sun_flare_run_test)
add_executable(dgf_run_stations_test tests/run_stations_test.cpp)
target_link_libraries(dgf_run_stations_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_run_stations_test COMMAND dgf_run_stations_test)
add_executable(dgf_speed_shadow_test tests/speed_shadow_test.cpp)
target_link_libraries(dgf_speed_shadow_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_speed_shadow_test COMMAND dgf_speed_shadow_test)
add_executable(dgf_station_trainlen_test tests/station_trainlen_test.cpp)
target_link_libraries(dgf_station_trainlen_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_station_trainlen_test COMMAND dgf_station_trainlen_test)
add_executable(dgf_continue_seat_test tests/continue_seat_test.cpp)
target_link_libraries(dgf_continue_seat_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_continue_seat_test COMMAND dgf_continue_seat_test)
add_executable(dgf_continue_retry_test tests/continue_retry_test.cpp)
target_link_libraries(dgf_continue_retry_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_continue_retry_test COMMAND dgf_continue_retry_test)
add_executable(dgf_continue_series_test tests/continue_series_test.cpp)
target_link_libraries(dgf_continue_series_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_continue_series_test COMMAND dgf_continue_series_test)
add_executable(dgf_sig_bridge_test tests/sig_bridge_test.cpp)
target_link_libraries(dgf_sig_bridge_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sig_bridge_test COMMAND dgf_sig_bridge_test)
add_executable(dgf_wall_span_staleness_test tests/wall_span_staleness_test.cpp)
target_link_libraries(dgf_wall_span_staleness_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_wall_span_staleness_test COMMAND dgf_wall_span_staleness_test)
add_executable(dgf_pdb_decode_test tests/pdb_decode_test.cpp)
target_link_libraries(dgf_pdb_decode_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_pdb_decode_test COMMAND dgf_pdb_decode_test)

add_executable(dgf_rail_bed_model_test tests/rail_bed_model_test.cpp)
target_link_libraries(dgf_rail_bed_model_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_rail_bed_model_test COMMAND dgf_rail_bed_model_test)
# The authored rail models (trRilRendRail -> AMS RLnnXmm_0.ams): token tables, mesh decode, emitter.
add_executable(dgf_rail_models_test tests/rail_models_test.cpp)
target_link_libraries(dgf_rail_models_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_rail_models_test COMMAND dgf_rail_models_test)
find_package(Threads REQUIRED)
target_link_libraries(dgf_draw_pipeline_test PRIVATE Threads::Threads)
add_test(NAME dgf_draw_pipeline_test COMMAND dgf_draw_pipeline_test)
# The EC1A-masked oki batch draws after the colour-only objects (route audit, Osaka 31 left mesh fence): the real
# OkiMaskOrder + DrawPacketWriter record-run splice driven like the oki object loop of gl_renderer.h.
add_executable(dgf_oki_mask_order_test tests/oki_mask_order_test.cpp)
target_link_libraries(dgf_oki_mask_order_test PRIVATE dgf_gamelogic)
target_link_libraries(dgf_oki_mask_order_test PRIVATE ${DGF_ATOMIC_LINK})
target_link_libraries(dgf_oki_mask_order_test PRIVATE Threads::Threads)
add_test(NAME dgf_oki_mask_order_test COMMAND dgf_oki_mask_order_test)
# 2D sprite batch GL state: cull OFF like the original (ALMaterialImpGLES::ApplyEtc 0x386620)
add_executable(dgf_sprite_batch_state_test tests/sprite_batch_state_test.cpp)
target_link_libraries(dgf_sprite_batch_state_test PRIVATE dgf_gamelogic)
target_link_libraries(dgf_sprite_batch_state_test PRIVATE ${DGF_ATOMIC_LINK})
target_link_libraries(dgf_sprite_batch_state_test PRIVATE Threads::Threads)
add_test(NAME dgf_sprite_batch_state_test COMMAND dgf_sprite_batch_state_test)
# The sprite batch's per-vertex colour record: DALPrimDraw 0x19da24 primType 2 as one draw (render/sprite_corner_quad.h)
add_executable(dgf_sprite_corner_quad_test tests/sprite_corner_quad_test.cpp)
target_link_libraries(dgf_sprite_corner_quad_test PRIVATE dgf_gamelogic)
target_link_libraries(dgf_sprite_corner_quad_test PRIVATE ${DGF_ATOMIC_LINK})
target_link_libraries(dgf_sprite_corner_quad_test PRIVATE Threads::Threads)
add_test(NAME dgf_sprite_corner_quad_test COMMAND dgf_sprite_corner_quad_test)
# The legacy menu underlay that draws nothing over the clear (render/menu_underlay.h)
add_executable(dgf_menu_underlay_test tests/menu_underlay_test.cpp)
add_test(NAME dgf_menu_underlay_test COMMAND dgf_menu_underlay_test)
# The retained unused sprite nodes of the last tick (DGF_SPRITE_GHOST)
add_executable(dgf_sprite_ghost_test tests/sprite_ghost_test.cpp)
gfx_fp_flags(dgf_sprite_ghost_test)
target_link_libraries(dgf_sprite_ghost_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_sprite_ghost_test COMMAND dgf_sprite_ghost_test)

set(DGF_ORIGINAL_BINARY "$ENV{DGF_ORIGINAL_BINARY}" CACHE FILEPATH
    "Original dgf ELF for the coverage-check target")
set(DGF_ORIGINAL_DOCS "$ENV{DGF_ORIGINAL_DOCS}" CACHE PATH
    "RE documentation dir for the coverage-check target")

if(DGF_ORIGINAL_BINARY AND DGF_ORIGINAL_DOCS)
    # Mechanical porting-completeness harness:
    # exits nonzero while any game-family function/data lacks an implementation
    # or 0xADDR anchor in src/. Not part of default build: run explicitly.
    add_custom_target(coverage-check
        COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/coverage/coverage.py
                ${DGF_ORIGINAL_BINARY} ${CMAKE_SOURCE_DIR}/src
                --docs ${DGF_ORIGINAL_DOCS}
                --json ${CMAKE_BINARY_DIR}/coverage.json
        COMMENT "Mechanical diff: original ELF vs clean-room src/"
        USES_TERMINAL)
    set_target_properties(coverage-check PROPERTIES EXCLUDE_FROM_ALL TRUE)
else()
    add_custom_target(coverage-check
        COMMAND ${CMAKE_COMMAND} -E echo
            "coverage-check: set -DDGF_ORIGINAL_BINARY=... -DDGF_ORIGINAL_DOCS=...,"
            "or export DGF_ORIGINAL_BINARY + DGF_ORIGINAL_DOCS, to enable"
        USES_TERMINAL)
endif()

# Data-driven game-data / stage-data plumbing (initGameData 0x1a078c,
# changeLoadMap 0x1ee3a8, the Get* stage accessors) against the corpus
# extracted by tools/extract_stage_data.py.
add_executable(dgf_stage_data_test tests/stage_data_test.cpp)
target_link_libraries(dgf_stage_data_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_stage_data_test COMMAND dgf_stage_data_test)

add_executable(dgf_diagram_id_map_test tests/diagram_id_map_test.cpp)
target_link_libraries(dgf_diagram_id_map_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_diagram_id_map_test COMMAND dgf_diagram_id_map_test)

add_executable(dgf_mmenu_test tests/mmenu_test.cpp)
gfx_fp_flags(dgf_mmenu_test)
target_link_libraries(dgf_mmenu_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_mmenu_test COMMAND dgf_mmenu_test)
add_executable(dgf_draw_effect_all_test tests/draw_effect_all_test.cpp)
gfx_fp_flags(dgf_draw_effect_all_test)
target_link_libraries(dgf_draw_effect_all_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_draw_effect_all_test COMMAND dgf_draw_effect_all_test)
add_executable(dgf_mmenu_selready_test tests/mmenu_selready_test.cpp)
gfx_fp_flags(dgf_mmenu_selready_test)
target_link_libraries(dgf_mmenu_selready_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_mmenu_selready_test COMMAND dgf_mmenu_selready_test)
# L2 model-draw DAL port (GFX port: the 4 DALModel* functions — DALModelInit
# 0x198f64, DALModelDraw 0x19b958, DALModelExecCommand 0x19be54,
# DALModelDrawStart 0x19b1ac — + the AL framework classes they need: ALNode/
# ALNodeImp, ALModelImp, ALMaterial, ALTextureImp; byte-exact on the draw-command
# output + queue order, re-implemented 64-bit).
add_executable(dgf_gfx_dal_model_init_test tests/gfx_dal_model_init_test.cpp)
gfx_fp_flags(dgf_gfx_dal_model_init_test)
add_test(NAME dgf_gfx_dal_model_init_test COMMAND dgf_gfx_dal_model_init_test)
add_executable(dgf_gfx_dal_model_draw_test tests/gfx_dal_model_draw_test.cpp)
gfx_fp_flags(dgf_gfx_dal_model_draw_test)
add_test(NAME dgf_gfx_dal_model_draw_test COMMAND dgf_gfx_dal_model_draw_test)
add_executable(dgf_gfx_dal_model_exec_test tests/gfx_dal_model_exec_test.cpp)
gfx_fp_flags(dgf_gfx_dal_model_exec_test)
add_test(NAME dgf_gfx_dal_model_exec_test COMMAND dgf_gfx_dal_model_exec_test)
add_executable(dgf_gfx_dal_model_drawstart_test tests/gfx_dal_model_drawstart_test.cpp)
gfx_fp_flags(dgf_gfx_dal_model_drawstart_test)
add_test(NAME dgf_gfx_dal_model_drawstart_test COMMAND dgf_gfx_dal_model_drawstart_test)
# L2 model-draw DAL host seams (GFX port: the LIVE host definitions of the
# AL framework seams + the retained-model host state they drive; exercises
# each seam against known inputs and runs the DALModel* functions end-to-end
# on host-built objects).
add_executable(dgf_gfx_al_seams_host_test tests/gfx_al_seams_host_test.cpp)
gfx_fp_flags(dgf_gfx_al_seams_host_test)
add_test(NAME dgf_gfx_al_seams_host_test COMMAND dgf_gfx_al_seams_host_test)

# L6 DAL framework foundation (GFX port: the remaining DAL functions —
# DALInit, DALModelGetLast, DALScreenAdd+DALScreenExecCommand,
# DALUpdaterAdd+DALUpdaterExecCommand, DALPrimAdd+DALPrimDrawStart+
# DALPrimExecCommand, DALPlaySound — + the 5 AL framework classes:
# ALScreenImp, ALUpdaterImp, ALSoundImp, ALHashPoolImp; byte-exact on the
# draw-command output + queue order, re-implemented 64-bit).
add_executable(dgf_gfx_dal_init_test tests/gfx_dal_init_test.cpp)
gfx_fp_flags(dgf_gfx_dal_init_test)
add_test(NAME dgf_gfx_dal_init_test COMMAND dgf_gfx_dal_init_test)
add_executable(dgf_gfx_dal_frame_test tests/gfx_dal_frame_test.cpp)
gfx_fp_flags(dgf_gfx_dal_frame_test)
add_test(NAME dgf_gfx_dal_frame_test COMMAND dgf_gfx_dal_frame_test)
add_executable(dgf_gfx_dal_model_test tests/gfx_dal_model_test.cpp)
gfx_fp_flags(dgf_gfx_dal_model_test)
add_test(NAME dgf_gfx_dal_model_test COMMAND dgf_gfx_dal_model_test)
add_executable(dgf_gfx_dal_sound_test tests/gfx_dal_sound_test.cpp)
gfx_fp_flags(dgf_gfx_dal_sound_test)
add_test(NAME dgf_gfx_dal_sound_test COMMAND dgf_gfx_dal_sound_test)
add_executable(dgf_gfx_al_hashpool_test tests/gfx_al_hashpool_test.cpp)
gfx_fp_flags(dgf_gfx_al_hashpool_test)
add_test(NAME dgf_gfx_al_hashpool_test COMMAND dgf_gfx_al_hashpool_test)
add_executable(dgf_gfx_dal_updater_test tests/gfx_dal_updater_test.cpp)
gfx_fp_flags(dgf_gfx_dal_updater_test)
add_test(NAME dgf_gfx_dal_updater_test COMMAND dgf_gfx_dal_updater_test)
add_executable(dgf_gfx_dal_screen_test tests/gfx_dal_screen_test.cpp)
gfx_fp_flags(dgf_gfx_dal_screen_test)
add_test(NAME dgf_gfx_dal_screen_test COMMAND dgf_gfx_dal_screen_test)
add_executable(dgf_gfx_dal_prim_test tests/gfx_dal_prim_test.cpp)
gfx_fp_flags(dgf_gfx_dal_prim_test)
add_test(NAME dgf_gfx_dal_prim_test COMMAND dgf_gfx_dal_prim_test)
# L4 seam bindings (GFX port: the real cull pdbCheckBound 0x1a99c8 + the
# PdbOn/OffTexture + PdbOn/OffLight + WinSetDBBaseColorRGBF/WinSetSpecularS
# seam bindings — the render-path L4 seams that were no-ops).
add_executable(dgf_gfx_pdb_checkbound_test tests/gfx_pdb_checkbound_test.cpp)
gfx_fp_flags(dgf_gfx_pdb_checkbound_test)
target_link_libraries(dgf_gfx_pdb_checkbound_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_pdb_checkbound_test COMMAND dgf_gfx_pdb_checkbound_test)
add_executable(dgf_gfx_pdb_onoff_tex_light_test tests/gfx_pdb_onoff_tex_light_test.cpp)
gfx_fp_flags(dgf_gfx_pdb_onoff_tex_light_test)
target_link_libraries(dgf_gfx_pdb_onoff_tex_light_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_pdb_onoff_tex_light_test COMMAND dgf_gfx_pdb_onoff_tex_light_test)
add_executable(dgf_gfx_winset_dbcolor_test tests/gfx_winset_dbcolor_test.cpp)
gfx_fp_flags(dgf_gfx_winset_dbcolor_test)
target_link_libraries(dgf_gfx_winset_dbcolor_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_winset_dbcolor_test COMMAND dgf_gfx_winset_dbcolor_test)
# L6 integration wiring (GFX port: the production no-ops forward to the
# byte-exact bodies with the original's argument sources — DispStationInt ->
# gfx::dispStationInt, procDispConductor -> gfx::procDispConductor — and the
# menu-boot phase drives the 17-slot leaf chain once per menu frame. Includes
# game_loop.h, so it links dgf_gamelogic (unlike the header-only dal/al tests).
add_executable(dgf_gfx_l6_wiring_test tests/gfx_l6_wiring_test.cpp)
gfx_fp_flags(dgf_gfx_l6_wiring_test)
target_link_libraries(dgf_gfx_l6_wiring_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_l6_wiring_test COMMAND dgf_gfx_l6_wiring_test)

# Wave-1 GFX byte-exact ports (12 menu/cursor/auto/check functions) — header-only
# impls in graphics/*.h + their lock tests (op-sequence vs the disasm; UNBOUND,
# no host wiring). Allmenu arrow Enmove/Inmove/Moveloop/Pomove/Psmove/Stmove +
# Attach_Enmove + x_button, AutoRun_Init, CheckEventLecture, CheckSpecialModel,
# Cursor2_Move.
add_executable(dgf_gfx_allmenu_arrow_enmove_test tests/allmenu_arrow_enmove_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_arrow_enmove_test)
add_test(NAME dgf_gfx_allmenu_arrow_enmove_test COMMAND dgf_gfx_allmenu_arrow_enmove_test)
add_executable(dgf_gfx_allmenu_arrow_inmove_test tests/allmenu_arrow_inmove_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_arrow_inmove_test)
add_test(NAME dgf_gfx_allmenu_arrow_inmove_test COMMAND dgf_gfx_allmenu_arrow_inmove_test)
add_executable(dgf_gfx_allmenu_arrow_moveloop_test tests/allmenu_arrow_moveloop_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_arrow_moveloop_test)
add_test(NAME dgf_gfx_allmenu_arrow_moveloop_test COMMAND dgf_gfx_allmenu_arrow_moveloop_test)
add_executable(dgf_gfx_allmenu_arrow_pomove_test tests/allmenu_arrow_pomove_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_arrow_pomove_test)
add_test(NAME dgf_gfx_allmenu_arrow_pomove_test COMMAND dgf_gfx_allmenu_arrow_pomove_test)
add_executable(dgf_gfx_allmenu_arrow_psmove_test tests/allmenu_arrow_psmove_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_arrow_psmove_test)
add_test(NAME dgf_gfx_allmenu_arrow_psmove_test COMMAND dgf_gfx_allmenu_arrow_psmove_test)
add_executable(dgf_gfx_allmenu_arrow_stmove_test tests/allmenu_arrow_stmove_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_arrow_stmove_test)
add_test(NAME dgf_gfx_allmenu_arrow_stmove_test COMMAND dgf_gfx_allmenu_arrow_stmove_test)
add_executable(dgf_gfx_allmenu_attach_enmove_test tests/allmenu_attach_enmove_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_attach_enmove_test)
add_test(NAME dgf_gfx_allmenu_attach_enmove_test COMMAND dgf_gfx_allmenu_attach_enmove_test)
add_executable(dgf_gfx_allmenu_x_button_test tests/allmenu_x_button_test.cpp)
gfx_fp_flags(dgf_gfx_allmenu_x_button_test)
add_test(NAME dgf_gfx_allmenu_x_button_test COMMAND dgf_gfx_allmenu_x_button_test)
add_executable(dgf_gfx_auto_run_init_test tests/auto_run_init_test.cpp)
gfx_fp_flags(dgf_gfx_auto_run_init_test)
add_test(NAME dgf_gfx_auto_run_init_test COMMAND dgf_gfx_auto_run_init_test)
add_executable(dgf_gfx_check_event_lecture_test tests/check_event_lecture_test.cpp)
gfx_fp_flags(dgf_gfx_check_event_lecture_test)
add_test(NAME dgf_gfx_check_event_lecture_test COMMAND dgf_gfx_check_event_lecture_test)
add_executable(dgf_gfx_check_special_model_test tests/check_special_model_test.cpp)
gfx_fp_flags(dgf_gfx_check_special_model_test)
add_test(NAME dgf_gfx_check_special_model_test COMMAND dgf_gfx_check_special_model_test)
add_executable(dgf_gfx_check_special_model_forwarder_test
               tests/check_special_model_forwarder_test.cpp)
target_link_libraries(dgf_gfx_check_special_model_forwarder_test
                      PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_check_special_model_forwarder_test
         COMMAND dgf_gfx_check_special_model_forwarder_test)
add_executable(dgf_gfx_cursor2_move_test tests/cursor2_move_test.cpp)
gfx_fp_flags(dgf_gfx_cursor2_move_test)
add_test(NAME dgf_gfx_cursor2_move_test COMMAND dgf_gfx_cursor2_move_test)

# ── Wave 2b + Wave 3 graphics ports (subagent batch: 22 byte-exact function
# ports, each a header-only port + lock test verified standalone) ──
add_executable(dgf_gfx_read_map_main_test tests/read_map_main_test.cpp)
gfx_fp_flags(dgf_gfx_read_map_main_test)
add_test(NAME dgf_gfx_read_map_main_test COMMAND dgf_gfx_read_map_main_test)
add_executable(dgf_gfx_read_map_train_test tests/read_map_train_test.cpp)
gfx_fp_flags(dgf_gfx_read_map_train_test)
add_test(NAME dgf_gfx_read_map_train_test COMMAND dgf_gfx_read_map_train_test)
add_executable(dgf_gfx_common_map_func_test tests/common_map_func_test.cpp)
gfx_fp_flags(dgf_gfx_common_map_func_test)
add_test(NAME dgf_gfx_common_map_func_test COMMAND dgf_gfx_common_map_func_test)
add_executable(dgf_gfx_destroy_taikenmenu_test tests/destroy_taikenmenu_test.cpp)
gfx_fp_flags(dgf_gfx_destroy_taikenmenu_test)
add_test(NAME dgf_gfx_destroy_taikenmenu_test COMMAND dgf_gfx_destroy_taikenmenu_test)
add_executable(dgf_gfx_destroy_exammenu_test tests/destroy_exammenu_test.cpp)
gfx_fp_flags(dgf_gfx_destroy_exammenu_test)
add_test(NAME dgf_gfx_destroy_exammenu_test COMMAND dgf_gfx_destroy_exammenu_test)
add_executable(dgf_gfx_destroy_intromenu_test tests/destroy_intromenu_test.cpp)
gfx_fp_flags(dgf_gfx_destroy_intromenu_test)
add_test(NAME dgf_gfx_destroy_intromenu_test COMMAND dgf_gfx_destroy_intromenu_test)
add_executable(dgf_gfx_free_pdb_test tests/free_pdb_test.cpp)
gfx_fp_flags(dgf_gfx_free_pdb_test)
add_test(NAME dgf_gfx_free_pdb_test COMMAND dgf_gfx_free_pdb_test)
add_executable(dgf_gfx_free_pdb_ctl_test tests/free_pdb_ctl_test.cpp)
gfx_fp_flags(dgf_gfx_free_pdb_ctl_test)
add_test(NAME dgf_gfx_free_pdb_ctl_test COMMAND dgf_gfx_free_pdb_ctl_test)
add_executable(dgf_gfx_open_pdb_id_test tests/open_pdb_id_test.cpp)
gfx_fp_flags(dgf_gfx_open_pdb_id_test)
add_test(NAME dgf_gfx_open_pdb_id_test COMMAND dgf_gfx_open_pdb_id_test)
add_executable(dgf_gfx_proc_lib_train_model_test tests/proc_lib_train_model_test.cpp)
gfx_fp_flags(dgf_gfx_proc_lib_train_model_test)
add_test(NAME dgf_gfx_proc_lib_train_model_test COMMAND dgf_gfx_proc_lib_train_model_test)
add_executable(dgf_gfx_get_sig_anim_no_test tests/get_sig_anim_no_test.cpp)
gfx_fp_flags(dgf_gfx_get_sig_anim_no_test)
add_test(NAME dgf_gfx_get_sig_anim_no_test COMMAND dgf_gfx_get_sig_anim_no_test)
add_executable(dgf_gfx_over_take_fade_out_test tests/over_take_fade_out_test.cpp)
gfx_fp_flags(dgf_gfx_over_take_fade_out_test)
add_test(NAME dgf_gfx_over_take_fade_out_test COMMAND dgf_gfx_over_take_fade_out_test)
add_executable(dgf_gfx_free_txm_trans_test tests/free_txm_trans_test.cpp)
gfx_fp_flags(dgf_gfx_free_txm_trans_test)
add_test(NAME dgf_gfx_free_txm_trans_test COMMAND dgf_gfx_free_txm_trans_test)
add_executable(dgf_gfx_set_map_tex_trans_test tests/set_map_tex_trans_test.cpp)
gfx_fp_flags(dgf_gfx_set_map_tex_trans_test)
add_test(NAME dgf_gfx_set_map_tex_trans_test COMMAND dgf_gfx_set_map_tex_trans_test)
add_executable(dgf_gfx_map_txm_dat_test tests/map_txm_dat_test.cpp)
gfx_fp_flags(dgf_gfx_map_txm_dat_test)
add_test(NAME dgf_gfx_map_txm_dat_test COMMAND dgf_gfx_map_txm_dat_test)
add_executable(dgf_gfx_map_pdb_test tests/map_pdb_test.cpp)
gfx_fp_flags(dgf_gfx_map_pdb_test)
add_test(NAME dgf_gfx_map_pdb_test COMMAND dgf_gfx_map_pdb_test)
add_executable(dgf_gfx_set_dead_line_event_point_top_test tests/set_dead_line_event_point_top_test.cpp)
gfx_fp_flags(dgf_gfx_set_dead_line_event_point_top_test)
add_test(NAME dgf_gfx_set_dead_line_event_point_top_test COMMAND dgf_gfx_set_dead_line_event_point_top_test)
add_executable(dgf_gfx_set_atc_event_point_top_test tests/set_atc_event_point_top_test.cpp)
gfx_fp_flags(dgf_gfx_set_atc_event_point_top_test)
add_test(NAME dgf_gfx_set_atc_event_point_top_test COMMAND dgf_gfx_set_atc_event_point_top_test)
add_executable(dgf_gfx_set_speed_event_point_top_test tests/set_speed_event_point_top_test.cpp)
gfx_fp_flags(dgf_gfx_set_speed_event_point_top_test)
add_test(NAME dgf_gfx_set_speed_event_point_top_test COMMAND dgf_gfx_set_speed_event_point_top_test)
add_executable(dgf_gfx_set_sig_event_front_test tests/set_sig_event_front_test.cpp)
gfx_fp_flags(dgf_gfx_set_sig_event_front_test)
add_test(NAME dgf_gfx_set_sig_event_front_test COMMAND dgf_gfx_set_sig_event_front_test)
add_executable(dgf_gfx_init_title_test tests/init_title_test.cpp)
gfx_fp_flags(dgf_gfx_init_title_test)
add_test(NAME dgf_gfx_init_title_test COMMAND dgf_gfx_init_title_test)
add_executable(dgf_gfx_init_tit_circle_test tests/init_tit_circle_test.cpp)
gfx_fp_flags(dgf_gfx_init_tit_circle_test)
add_test(NAME dgf_gfx_init_tit_circle_test COMMAND dgf_gfx_init_tit_circle_test)
add_executable(dgf_gfx_init_start_demo_fade_test tests/init_start_demo_fade_test.cpp)
gfx_fp_flags(dgf_gfx_init_start_demo_fade_test)
add_test(NAME dgf_gfx_init_start_demo_fade_test COMMAND dgf_gfx_init_start_demo_fade_test)
add_executable(dgf_gfx_free_spr_attach_test tests/free_spr_attach_test.cpp)
gfx_fp_flags(dgf_gfx_free_spr_attach_test)
add_test(NAME dgf_gfx_free_spr_attach_test COMMAND dgf_gfx_free_spr_attach_test)
add_executable(dgf_gfx_free_se_all_test tests/free_se_all_test.cpp)
gfx_fp_flags(dgf_gfx_free_se_all_test)
add_test(NAME dgf_gfx_free_se_all_test COMMAND dgf_gfx_free_se_all_test)
add_executable(dgf_gfx_release_al_texture_test tests/release_al_texture_test.cpp)
gfx_fp_flags(dgf_gfx_release_al_texture_test)
add_test(NAME dgf_gfx_release_al_texture_test COMMAND dgf_gfx_release_al_texture_test)
add_executable(dgf_gfx_dispbg_test tests/dispbg_test.cpp)
gfx_fp_flags(dgf_gfx_dispbg_test)
add_test(NAME dgf_gfx_dispbg_test COMMAND dgf_gfx_dispbg_test)
add_executable(dgf_gfx_dispbright_test tests/dispbright_test.cpp)
gfx_fp_flags(dgf_gfx_dispbright_test)
add_test(NAME dgf_gfx_dispbright_test COMMAND dgf_gfx_dispbright_test)
# __draw_1/__draw_0 (0x1aa199/0x1aa289) the BgPic per-frame color-fade
# driver: the byte-exact impl + lock test in graphics/bgpic_draw.h (the
# 72-instruction bodies are identical; NEON lane math == trunc(delta/5) +
# snap-to-dst, the 0x6ce1c0/0x6ce1d0 block layout, the 4 alpha-preserving
# bgpic color slots).
add_executable(dgf_gfx_bgpic_draw_test tests/bgpic_draw_test.cpp)
gfx_fp_flags(dgf_gfx_bgpic_draw_test)
target_link_libraries(dgf_gfx_bgpic_draw_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_gfx_bgpic_draw_test COMMAND dgf_gfx_bgpic_draw_test)
add_executable(dgf_gfx_disp_title_station_test tests/disp_title_station_test.cpp)
gfx_fp_flags(dgf_gfx_disp_title_station_test)
add_test(NAME dgf_gfx_disp_title_station_test COMMAND dgf_gfx_disp_title_station_test)
add_executable(dgf_gfx_train_main_test tests/train_main_test.cpp)
gfx_fp_flags(dgf_gfx_train_main_test)
add_test(NAME dgf_gfx_train_main_test COMMAND dgf_gfx_train_main_test)
add_executable(dgf_gfx_train_viewer_test tests/train_viewer_test.cpp)
gfx_fp_flags(dgf_gfx_train_viewer_test)
add_test(NAME dgf_gfx_train_viewer_test COMMAND dgf_gfx_train_viewer_test)
add_executable(dgf_gfx_map_viewer3_test tests/map_viewer3_test.cpp)
gfx_fp_flags(dgf_gfx_map_viewer3_test)
add_test(NAME dgf_gfx_map_viewer3_test COMMAND dgf_gfx_map_viewer3_test)
add_executable(dgf_gfx_init_ril_train_test tests/init_ril_train_test.cpp)
gfx_fp_flags(dgf_gfx_init_ril_train_test)
add_test(NAME dgf_gfx_init_ril_train_test COMMAND dgf_gfx_init_ril_train_test)
add_executable(dgf_gfx_init_all_train_model_test tests/init_all_train_model_test.cpp)
gfx_fp_flags(dgf_gfx_init_all_train_model_test)
add_test(NAME dgf_gfx_init_all_train_model_test COMMAND dgf_gfx_init_all_train_model_test)
add_executable(dgf_gfx_init_train_mdl_table_test tests/init_train_mdl_table_test.cpp)
gfx_fp_flags(dgf_gfx_init_train_mdl_table_test)
add_test(NAME dgf_gfx_init_train_mdl_table_test COMMAND dgf_gfx_init_train_mdl_table_test)
add_executable(dgf_gfx_tr_init_rot_matrix_test tests/tr_init_rot_matrix_test.cpp)
gfx_fp_flags(dgf_gfx_tr_init_rot_matrix_test)
add_test(NAME dgf_gfx_tr_init_rot_matrix_test COMMAND dgf_gfx_tr_init_rot_matrix_test)
add_executable(dgf_gfx_set_rend_pow_dist_test tests/set_rend_pow_dist_test.cpp)
gfx_fp_flags(dgf_gfx_set_rend_pow_dist_test)
add_test(NAME dgf_gfx_set_rend_pow_dist_test COMMAND dgf_gfx_set_rend_pow_dist_test)
add_executable(dgf_gfx_init_view_volume_vec_test tests/init_view_volume_vec_test.cpp)
gfx_fp_flags(dgf_gfx_init_view_volume_vec_test)
add_test(NAME dgf_gfx_init_view_volume_vec_test COMMAND dgf_gfx_init_view_volume_vec_test)
add_executable(dgf_gfx_init_score_test tests/init_score_test.cpp)
gfx_fp_flags(dgf_gfx_init_score_test)
add_test(NAME dgf_gfx_init_score_test COMMAND dgf_gfx_init_score_test)
add_executable(dgf_gfx_init_scoresubj_test tests/init_scoresubj_test.cpp)
gfx_fp_flags(dgf_gfx_init_scoresubj_test)
add_test(NAME dgf_gfx_init_scoresubj_test COMMAND dgf_gfx_init_scoresubj_test)
add_executable(dgf_gfx_free_scoresubj_test tests/free_scoresubj_test.cpp)
gfx_fp_flags(dgf_gfx_free_scoresubj_test)
add_test(NAME dgf_gfx_free_scoresubj_test COMMAND dgf_gfx_free_scoresubj_test)
add_executable(dgf_gfx_test_process_test tests/test_process_test.cpp)
gfx_fp_flags(dgf_gfx_test_process_test)
add_test(NAME dgf_gfx_test_process_test COMMAND dgf_gfx_test_process_test)
add_executable(dgf_gfx_test_kan_process_test tests/test_kan_process_test.cpp)
gfx_fp_flags(dgf_gfx_test_kan_process_test)
add_test(NAME dgf_gfx_test_kan_process_test COMMAND dgf_gfx_test_kan_process_test)
add_executable(dgf_gfx_test_nor_process_test tests/test_nor_process_test.cpp)
gfx_fp_flags(dgf_gfx_test_nor_process_test)
add_test(NAME dgf_gfx_test_nor_process_test COMMAND dgf_gfx_test_nor_process_test)
add_executable(dgf_gfx_entry_word_menu_test tests/entry_word_menu_test.cpp)
gfx_fp_flags(dgf_gfx_entry_word_menu_test)
add_test(NAME dgf_gfx_entry_word_menu_test COMMAND dgf_gfx_entry_word_menu_test)
add_executable(dgf_gfx_entry_word_menu_once_test tests/entry_word_menu_once_test.cpp)
gfx_fp_flags(dgf_gfx_entry_word_menu_once_test)
add_test(NAME dgf_gfx_entry_word_menu_once_test COMMAND dgf_gfx_entry_word_menu_once_test)
add_executable(dgf_gfx_put_wordmenu_msg_test tests/put_wordmenu_msg_test.cpp)
gfx_fp_flags(dgf_gfx_put_wordmenu_msg_test)
add_test(NAME dgf_gfx_put_wordmenu_msg_test COMMAND dgf_gfx_put_wordmenu_msg_test)
add_executable(dgf_gfx_drawf_partsinit_test tests/drawf_partsinit_test.cpp)
gfx_fp_flags(dgf_gfx_drawf_partsinit_test)
add_test(NAME dgf_gfx_drawf_partsinit_test COMMAND dgf_gfx_drawf_partsinit_test)
add_executable(dgf_gfx_set_outer_view_test tests/set_outer_view_test.cpp)
gfx_fp_flags(dgf_gfx_set_outer_view_test)
add_test(NAME dgf_gfx_set_outer_view_test COMMAND dgf_gfx_set_outer_view_test)
add_executable(dgf_outer_view_test tests/outer_view_test.cpp)
gfx_fp_flags(dgf_outer_view_test)
add_test(NAME dgf_outer_view_test COMMAND dgf_outer_view_test)
add_executable(dgf_gfx_viewcom_read_data_test tests/viewcom_read_data_test.cpp)
gfx_fp_flags(dgf_gfx_viewcom_read_data_test)
add_test(NAME dgf_gfx_viewcom_read_data_test COMMAND dgf_gfx_viewcom_read_data_test)
add_executable(dgf_gfx_viewcom_set_test tests/viewcom_set_test.cpp)
gfx_fp_flags(dgf_gfx_viewcom_set_test)
add_test(NAME dgf_gfx_viewcom_set_test COMMAND dgf_gfx_viewcom_set_test)
add_executable(dgf_gfx_set_train_join_trigger_test tests/set_train_join_trigger_test.cpp)
gfx_fp_flags(dgf_gfx_set_train_join_trigger_test)
add_test(NAME dgf_gfx_set_train_join_trigger_test COMMAND dgf_gfx_set_train_join_trigger_test)
add_executable(dgf_gfx_set_train_join_game_stop_trigger_test tests/set_train_join_game_stop_trigger_test.cpp)
gfx_fp_flags(dgf_gfx_set_train_join_game_stop_trigger_test)
add_test(NAME dgf_gfx_set_train_join_game_stop_trigger_test COMMAND dgf_gfx_set_train_join_game_stop_trigger_test)
add_executable(dgf_gfx_set_train_join_stop_trigger_test tests/set_train_join_stop_trigger_test.cpp)
gfx_fp_flags(dgf_gfx_set_train_join_stop_trigger_test)
add_test(NAME dgf_gfx_set_train_join_stop_trigger_test COMMAND dgf_gfx_set_train_join_stop_trigger_test)
add_executable(dgf_gfx_set_join_tag_sub_test tests/set_join_tag_sub_test.cpp)
gfx_fp_flags(dgf_gfx_set_join_tag_sub_test)
add_test(NAME dgf_gfx_set_join_tag_sub_test COMMAND dgf_gfx_set_join_tag_sub_test)
add_executable(dgf_gfx_entry_pause_menu_main_test tests/entry_pause_menu_main_test.cpp)
gfx_fp_flags(dgf_gfx_entry_pause_menu_main_test)
add_test(NAME dgf_gfx_entry_pause_menu_main_test COMMAND dgf_gfx_entry_pause_menu_main_test)
add_executable(dgf_gfx_entry_pause_menu_sound_test tests/entry_pause_menu_sound_test.cpp)
gfx_fp_flags(dgf_gfx_entry_pause_menu_sound_test)
add_test(NAME dgf_gfx_entry_pause_menu_sound_test COMMAND dgf_gfx_entry_pause_menu_sound_test)
add_executable(dgf_gfx_entry_pause_menu_yesno_test tests/entry_pause_menu_yesno_test.cpp)
gfx_fp_flags(dgf_gfx_entry_pause_menu_yesno_test)
add_test(NAME dgf_gfx_entry_pause_menu_yesno_test COMMAND dgf_gfx_entry_pause_menu_yesno_test)
add_executable(dgf_gfx_init_kanji_test tests/init_kanji_test.cpp)
gfx_fp_flags(dgf_gfx_init_kanji_test)
add_test(NAME dgf_gfx_init_kanji_test COMMAND dgf_gfx_init_kanji_test)
add_executable(dgf_gfx_free_kanjiman_test tests/free_kanjiman_test.cpp)
gfx_fp_flags(dgf_gfx_free_kanjiman_test)
add_test(NAME dgf_gfx_free_kanjiman_test COMMAND dgf_gfx_free_kanjiman_test)
add_executable(dgf_gfx_prockanji_test tests/prockanji_test.cpp)
gfx_fp_flags(dgf_gfx_prockanji_test)
add_test(NAME dgf_gfx_prockanji_test COMMAND dgf_gfx_prockanji_test)
add_executable(dgf_gfx_init_map_train_test tests/init_map_train_test.cpp)
gfx_fp_flags(dgf_gfx_init_map_train_test)
add_test(NAME dgf_gfx_init_map_train_test COMMAND dgf_gfx_init_map_train_test)
add_executable(dgf_gfx_set_map_train_test tests/set_map_train_test.cpp)
gfx_fp_flags(dgf_gfx_set_map_train_test)
add_test(NAME dgf_gfx_set_map_train_test COMMAND dgf_gfx_set_map_train_test)
add_executable(dgf_gfx_map_anim_afae_model_test tests/map_anim_afae_model_test.cpp)
gfx_fp_flags(dgf_gfx_map_anim_afae_model_test)
add_test(NAME dgf_gfx_map_anim_afae_model_test COMMAND dgf_gfx_map_anim_afae_model_test)
add_executable(dgf_gfx_end_score_init_test tests/end_score_init_test.cpp)
gfx_fp_flags(dgf_gfx_end_score_init_test)
add_test(NAME dgf_gfx_end_score_init_test COMMAND dgf_gfx_end_score_init_test)
add_executable(dgf_gfx_proc_end_score_test tests/proc_end_score_test.cpp)
gfx_fp_flags(dgf_gfx_proc_end_score_test)
add_test(NAME dgf_gfx_proc_end_score_test COMMAND dgf_gfx_proc_end_score_test)
add_executable(dgf_gfx_end_roll_init_test tests/end_roll_init_test.cpp)
gfx_fp_flags(dgf_gfx_end_roll_init_test)
add_test(NAME dgf_gfx_end_roll_init_test COMMAND dgf_gfx_end_roll_init_test)
add_executable(dgf_gfx_obj_link_pdb_test tests/obj_link_pdb_test.cpp)
gfx_fp_flags(dgf_gfx_obj_link_pdb_test)
add_test(NAME dgf_gfx_obj_link_pdb_test COMMAND dgf_gfx_obj_link_pdb_test)
add_executable(dgf_gfx_proc_object_all_test tests/proc_object_all_test.cpp)
gfx_fp_flags(dgf_gfx_proc_object_all_test)
add_test(NAME dgf_gfx_proc_object_all_test COMMAND dgf_gfx_proc_object_all_test)
add_executable(dgf_gfx_set_train_obj_link_test tests/set_train_obj_link_test.cpp)
gfx_fp_flags(dgf_gfx_set_train_obj_link_test)
add_test(NAME dgf_gfx_set_train_obj_link_test COMMAND dgf_gfx_set_train_obj_link_test)
add_executable(dgf_gfx_proc_train_model_test tests/proc_train_model_test.cpp)
gfx_fp_flags(dgf_gfx_proc_train_model_test)
add_test(NAME dgf_gfx_proc_train_model_test COMMAND dgf_gfx_proc_train_model_test)
add_executable(dgf_gfx_tree_render_test tests/tree_render_test.cpp)
gfx_fp_flags(dgf_gfx_tree_render_test)
add_test(NAME dgf_gfx_tree_render_test COMMAND dgf_gfx_tree_render_test)
add_executable(dgf_gfx_poly_sort_test tests/poly_sort_test.cpp)
gfx_fp_flags(dgf_gfx_poly_sort_test)
add_test(NAME dgf_gfx_poly_sort_test COMMAND dgf_gfx_poly_sort_test)
add_executable(dgf_gfx_screen_effects_test tests/screen_effects_test.cpp)
gfx_fp_flags(dgf_gfx_screen_effects_test)
add_test(NAME dgf_gfx_screen_effects_test COMMAND dgf_gfx_screen_effects_test)
add_executable(dgf_gfx_pdb_model_variants_test tests/pdb_model_variants_test.cpp)
gfx_fp_flags(dgf_gfx_pdb_model_variants_test)
add_test(NAME dgf_gfx_pdb_model_variants_test COMMAND dgf_gfx_pdb_model_variants_test)
add_executable(dgf_gfx_tdb_variants_b_test tests/tdb_variants_b_test.cpp)
gfx_fp_flags(dgf_gfx_tdb_variants_b_test)
add_test(NAME dgf_gfx_tdb_variants_b_test COMMAND dgf_gfx_tdb_variants_b_test)
add_executable(dgf_gfx_tdb_variants_a_test tests/tdb_variants_a_test.cpp)
gfx_fp_flags(dgf_gfx_tdb_variants_a_test)
add_test(NAME dgf_gfx_tdb_variants_a_test COMMAND dgf_gfx_tdb_variants_a_test)
add_executable(dgf_gfx_al_node_factory_test tests/al_node_factory_test.cpp)
gfx_fp_flags(dgf_gfx_al_node_factory_test)
add_test(NAME dgf_gfx_al_node_factory_test COMMAND dgf_gfx_al_node_factory_test)
add_executable(dgf_gfx_camera_update_test tests/camera_update_test.cpp)
gfx_fp_flags(dgf_gfx_camera_update_test)
add_test(NAME dgf_gfx_camera_update_test COMMAND dgf_gfx_camera_update_test)
add_executable(dgf_gfx_al_draw_test tests/al_draw_test.cpp)
gfx_fp_flags(dgf_gfx_al_draw_test)
add_test(NAME dgf_gfx_al_draw_test COMMAND dgf_gfx_al_draw_test)
add_executable(dgf_gfx_al_task_imp_test tests/al_task_imp_test.cpp)
gfx_fp_flags(dgf_gfx_al_task_imp_test)
add_test(NAME dgf_gfx_al_task_imp_test COMMAND dgf_gfx_al_task_imp_test)
add_executable(dgf_gfx_al_model_draw_test tests/al_model_draw_test.cpp)
gfx_fp_flags(dgf_gfx_al_model_draw_test)
add_test(NAME dgf_gfx_al_model_draw_test COMMAND dgf_gfx_al_model_draw_test)
add_executable(dgf_gfx_al_fade_test tests/al_fade_test.cpp)
gfx_fp_flags(dgf_gfx_al_fade_test)
add_test(NAME dgf_gfx_al_fade_test COMMAND dgf_gfx_al_fade_test)
add_executable(dgf_gfx_al_font_imp_test tests/al_font_imp_test.cpp)
gfx_fp_flags(dgf_gfx_al_font_imp_test)
add_test(NAME dgf_gfx_al_font_imp_test COMMAND dgf_gfx_al_font_imp_test)
add_executable(dgf_gfx_al_widget_imp_test tests/al_widget_imp_test.cpp)
gfx_fp_flags(dgf_gfx_al_widget_imp_test)
add_test(NAME dgf_gfx_al_widget_imp_test COMMAND dgf_gfx_al_widget_imp_test)
add_executable(dgf_gfx_al_sprite_draw_test tests/al_sprite_draw_test.cpp)
gfx_fp_flags(dgf_gfx_al_sprite_draw_test)
add_test(NAME dgf_gfx_al_sprite_draw_test COMMAND dgf_gfx_al_sprite_draw_test)
add_executable(dgf_gfx_al_mesh_collision_imp_test tests/al_mesh_collision_imp_test.cpp)
gfx_fp_flags(dgf_gfx_al_mesh_collision_imp_test)
add_test(NAME dgf_gfx_al_mesh_collision_imp_test COMMAND dgf_gfx_al_mesh_collision_imp_test)
add_executable(dgf_gfx_al_stream_imp_test tests/al_stream_imp_test.cpp)
gfx_fp_flags(dgf_gfx_al_stream_imp_test)
add_test(NAME dgf_gfx_al_stream_imp_test COMMAND dgf_gfx_al_stream_imp_test)
add_executable(dgf_gfx_al_motion_imp_test tests/al_motion_imp_test.cpp)
gfx_fp_flags(dgf_gfx_al_motion_imp_test)
add_test(NAME dgf_gfx_al_motion_imp_test COMMAND dgf_gfx_al_motion_imp_test)

# VIDEO subsystem behavioural test: moviePlay @ 0x2001f4 — the VideoPlayer
# state machine completes on update() (the only playing->complete transition),
# and the AALib yield seam (engine::s_alYield, the re-abstracted ALYield_
# @ 0x733458) advances it. Locks the no-spin guarantee: normal completion
# (yield -> complete -> IsPlayVideo()==0 breaks) and the skip-key path
# (mninkey[0] & 0x820 breaks on the first iteration) both exit.
add_executable(dgf_video_test tests/video_test.cpp)
target_link_libraries(dgf_video_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_video_test COMMAND dgf_video_test)

add_executable(dgf_tablemenu_create_test tests/tablemenu_create_test.cpp)
target_link_libraries(dgf_tablemenu_create_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_tablemenu_create_test COMMAND dgf_tablemenu_create_test)

add_executable(dgf_stop_arrival_bonus_test tests/stop_arrival_bonus_test.cpp)
target_link_libraries(dgf_stop_arrival_bonus_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_stop_arrival_bonus_test COMMAND dgf_stop_arrival_bonus_test)

add_executable(dgf_spd_section_gate_test tests/spd_section_gate_test.cpp)
target_link_libraries(dgf_spd_section_gate_test PRIVATE dgf_gamelogic)
add_test(NAME dgf_spd_section_gate_test COMMAND dgf_spd_section_gate_test)
# direct_window_test: the scene is drawn into the window's default framebuffer like the original (src/render/direct_window.h)
add_executable(dgf_direct_window_test tests/direct_window_test.cpp)
add_test(NAME dgf_direct_window_test COMMAND dgf_direct_window_test)

# fade_alpha_test: the fade alpha reaches the shader unchanged (src/render/fade_alpha.h)
add_executable(dgf_fade_alpha_test tests/fade_alpha_test.cpp)
add_test(NAME dgf_fade_alpha_test COMMAND dgf_fade_alpha_test)
