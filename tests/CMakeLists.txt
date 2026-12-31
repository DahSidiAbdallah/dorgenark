# Tests for Dorgenark's own features, on fake data: no game files, no PS2Recomp, no window.
#
#   run-tests.bat                  (Windows, from the repository's folder)
#   cmake -S tests -B build/tests && cmake --build build/tests && build/tests/rg_tests
#
# rg_tests runs every test; `rg_tests minimap` runs those whose name has "minimap" in it.
cmake_minimum_required(VERSION 3.20)
project(rg_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/warnings.cmake)

# The checks on GitHub turn warnings into errors; at home a warning only shows.
option(RG_TESTS_WERROR "Treat warnings in the tests as errors" OFF)

add_executable(rg_tests
    test_main.cpp
    test_achievements.cpp
    test_blink.cpp
    test_bounty.cpp
    test_button_glyphs.cpp
    test_control_guide.cpp
    test_ally_orders.cpp
    test_ally_sense.cpp
    test_attack_momentum.cpp
    test_battle_feel.cpp
    test_combo_routes.cpp
    test_keep_items.cpp
    test_lip_sync.cpp
    test_menu_equip.cpp
    test_far_blocks.cpp
    test_menu_pages.cpp
    test_play_style.cpp
    test_recomplauncher.cpp
    test_revelation_storage.cpp
    test_round.cpp
    test_save_marks.cpp
    test_problem_report.cpp
    test_toady.cpp
    test_sun_way.cpp
    test_standing.cpp
    test_still_pose.cpp
    test_place.cpp
    test_place_scan.cpp
    test_mirror.cpp
    test_prepared.cpp
    test_surface.cpp
    test_detail.cpp
    test_new_look.cpp
    test_living.cpp
    test_shade.cpp
    test_sun_window.cpp
    test_scene_record.cpp
    test_square_minimap.cpp
    test_transporter_reward.cpp
    test_travel_talk.cpp
    test_setup.cpp
    test_stutter.cpp
    test_watchdog.cpp
    # The game's own pure code, built as it is.
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/bounty_text.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/settings_list.cpp
)
target_include_directories(rg_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/dq8-gfx/src)

if (RG_TESTS_WERROR)
    rg_strict_warnings(rg_tests AS_ERRORS)
else ()
    rg_strict_warnings(rg_tests)
endif ()

# llvm-mingw: one .exe that needs no DLLs beside it.
if (MINGW)
    target_link_options(rg_tests PRIVATE -static)
endif ()

enable_testing()
add_test(NAME rg_tests COMMAND rg_tests)
