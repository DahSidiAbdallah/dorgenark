# The game executable: generated code for the main ELF and each overlay, the
# overlay manager, and main().

set(RG_OVERLAYS title insmenu normal factory insect)

# Generated code aliases memory across access widths and relies on wrapping
# integer arithmetic; keep the optimizer from assuming otherwise.
set(RG_GENERATED_FLAGS -O2 -g0 -fno-strict-aliasing -fwrapv)

# ee_fpu.h reaches the generated code only through its precompiled header;
# without it the EE float conversions would quietly round again.
if(CMAKE_DISABLE_PRECOMPILE_HEADERS)
    message(FATAL_ERROR "The generated code needs its precompiled header (ee_fpu.h); "
                        "configure without CMAKE_DISABLE_PRECOMPILE_HEADERS")
endif()

# One static library per generated tree. Each tree has its own
# ps2_recompiled_functions.h behind the same include guard, so a tree's own
# directory must come first on its include path and trees never share a TU.
function(rg_add_generated target dir)
    file(GLOB sources CONFIGURE_DEPENDS "${dir}/*.cpp")
    list(REMOVE_ITEM sources ${ARGN})
    list(LENGTH sources count)
    if(count EQUAL 0)
        message(FATAL_ERROR "No generated sources in ${dir}. Run: python setup.py recompile")
    endif()
    message(STATUS "${target}: ${count} generated translation units")

    add_library(${target} STATIC ${sources})
    target_include_directories(${target} BEFORE PRIVATE "${dir}")
    # Include paths, -msse4.1 and runtime definitions come from ps2_runtime.
    target_link_libraries(${target} PRIVATE ps2_runtime)
    target_compile_options(${target} PRIVATE ${RG_GENERATED_FLAGS})
    # One function per file and no file-local symbols, as ps2EntryRunner
    # itself assumes: batching them cuts the header parsing ~64-fold.
    set_target_properties(${target} PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 64)
    # ee_fpu.h overrides runtime macros, so it comes right after them.
    target_precompile_headers(${target} PRIVATE
        <ps2_runtime_macros.h> "${CMAKE_CURRENT_SOURCE_DIR}/ee_fpu.h" <ps2_runtime.h>
        <ps2_recompiled_functions.h> <ps2_recompiled_stubs.h>
        <ps2_syscalls.h> <ps2_stubs.h>)
endfunction()

# Main ELF: its register_functions.cpp defines the runtime's own function
# table (g_ps2RecompiledFunctionTable and friends).
rg_add_generated(rg_generated_main "${RG_GENERATED_DIR}/main")

# Overlays: their register_functions.cpp would define the same table symbols.
# Each is compiled instead through overlay_table.cpp.in, which renames them
# and exposes the table as a FunctionRegion for the overlay manager.
set(RG_OVERLAY_LIBS)
foreach(name IN LISTS RG_OVERLAYS)
    set(dir "${RG_GENERATED_DIR}/${name}")
    if(NOT EXISTS "${dir}/overlay_info.h")
        message(FATAL_ERROR "${dir}/overlay_info.h is missing. Run: python setup.py recompile")
    endif()
    rg_add_generated(rg_generated_${name} "${dir}" "${dir}/register_functions.cpp")
    target_include_directories(rg_generated_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    set(RG_OVERLAY_NAME "${name}")
    configure_file(overlay/overlay_table.cpp.in
        "${CMAKE_CURRENT_BINARY_DIR}/overlay_table_${name}.cpp" @ONLY)
    target_sources(rg_generated_${name} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/overlay_table_${name}.cpp")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/overlay_table_${name}.cpp" PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON SKIP_PRECOMPILE_HEADERS ON)
    list(APPEND RG_OVERLAY_LIBS rg_generated_${name})
endforeach()

# RetroAchievements' client library (C, MIT): the achievements' conditions
# and their evaluation, src/achievements.cpp being the host side (from the
# Deck Galaxy fork). The libretro, external-client and RAIntegration files
# are for other hosts.
file(GLOB RG_RCHEEVOS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/thirdparty/rcheevos/src/*.c"
    "${CMAKE_SOURCE_DIR}/thirdparty/rcheevos/src/rapi/*.c"
    "${CMAKE_SOURCE_DIR}/thirdparty/rcheevos/src/rcheevos/*.c"
    "${CMAKE_SOURCE_DIR}/thirdparty/rcheevos/src/rhash/*.c")
list(FILTER RG_RCHEEVOS_SOURCES EXCLUDE REGEX "rc_libretro|raintegration|rc_client_external")
add_library(rg_rcheevos STATIC ${RG_RCHEEVOS_SOURCES})
target_include_directories(rg_rcheevos PUBLIC
    "${CMAKE_SOURCE_DIR}/thirdparty/rcheevos/include"
    "${CMAKE_SOURCE_DIR}/thirdparty/rcheevos/src")
target_compile_definitions(rg_rcheevos PRIVATE RC_DISABLE_LUA=1 RC_NO_THREADS=1)

add_executable(roguegalaxy
    achievements.cpp
    main.cpp
    graphics.cpp
    art_fixes.cpp
    battle_rates.cpp
    static_pieces.cpp
    button_art.cpp
    button_glyphs.cpp
    camera_view.cpp
    dc_balance.cpp
    depth_reads.cpp
    dev_tools.cpp
    draw_distance.cpp
    ee_fpu.cpp
    flip_pacing.cpp
    font_trace.cpp
    gs_tripwire.cpp
    free_camera.cpp
    mouse_camera.cpp
    movie_audio.cpp
    quick_scenes.cpp
    return_hook.cpp
    instant_text.cpp
    bestiary.cpp
    full_map.cpp
    game_options.cpp
    bounty_places.cpp
    bounty_text.cpp
    bounty_hints.cpp
    skip_ability_scene.cpp
    keep_items.cpp
    factory_autobuild.cpp
    insect_care.cpp
    battle_hints.cpp
    gun_reload.cpp
    landing_marker.cpp
    lip_sync.cpp
    quarry_line.cpp
    revelation_storage.cpp
    alchemax_preview.cpp
    alchemax_almanac.cpp
    items_menu.cpp
    menu_rows.cpp
    menu_pages.cpp
    insect_team.cpp
    insectron_page.cpp
    toady_page.cpp
    menu_art.cpp
    menu_equip.cpp
    mouse_control.cpp
    ally_sense.cpp
    party_tactics.cpp
    pc_saves.cpp
    transporter_save.cpp
    companion_talk.cpp
    field_pace.cpp
    smooth_move.cpp
    lock_on.cpp
    battle_feel.cpp
    combo_routes.cpp
    help_sheets.cpp
    roaming.cpp
    libc_rand.cpp
    loading_screen.cpp
    map_chests.cpp
    native_renderer.cpp
    opening.cpp
    pcm_mixer.cpp
    problem_report.cpp
    process_priority.cpp
    text_language.cpp
    insectron_layouts.cpp
    voice_language.cpp
    widescreen.cpp
    hud_size.cpp
    inventory.cpp
    save_anywhere.cpp
    update_check.cpp
    scene_timing.cpp
    settings_list.cpp
    settings_pages.cpp
    sharp_letters.cpp
    shop_prices.cpp
    factory_sixty.cpp
    step_fixes.cpp
    stutter_watch.cpp
    stick_response.cpp
    texture_pack.cpp
    prompt_regions.cpp
    modern_controls.cpp
    square_minimap.cpp
    scene_blur.cpp
    scene_fires.cpp
    scene_surfaces.cpp
    transporter_reward.cpp
    team_command.cpp
    typeface_letters.cpp
    vif1_thread.cpp
    vu1_native.cpp
    draw_state_mirror.cpp
    native_capture.cpp
    native_2d.cpp
    native_effects.cpp
    native_producer.cpp
    native_regions.cpp
    native_wholes.cpp
    gif_events.cpp
    vu0_flags.cpp
    vu0_native.cpp
    watchdog.cpp
    overlay/overlay_manager.cpp
    debug/call_trace.cpp
    debug/crash_report.cpp
    debug/gs_census.cpp
    debug/gs_timing.cpp
    debug/host_stacks.cpp
    debug/hw_watch.cpp
    debug/input_script.cpp
    debug/pos_trace.cpp
    debug/burning_strike.cpp
    debug/challenge.cpp
    debug/encounter.cpp
    debug/force_return.cpp
    debug/jump_trace.cpp
    debug/renderdoc_trigger.cpp
    debug/sampler.cpp
    debug/stall_watch.cpp
    debug/selftest.cpp
    debug/vu1_replay.cpp
)
# The typefaces the Latin letters are redrawn from above 1x (typeface_letters.cpp),
# inside the executable: SIL Open Font License,
# thirdparty/fonts/rogue-letters/OFL.txt (the message font's, the menus',
# the names' and the title screen's, made from Andika, which itself is no
# longer inside: thirdparty/fonts/andika is what the tools build them from;
# the digits', made from
# Michroma; the members' names', made from Archivo Black); the
# Factory title's, "LEVEL UP !" and the Battle Recorder's (its titles' and
# its list words') and "Press", made from TeX Gyre Heros, and "Story", made
# from TeX Gyre Termes: GUST Font License,
# thirdparty/fonts/rogue-letters/GUST-FONT-LICENSE.txt; TeX Gyre Heros itself
# (words of another family than the menu font's):
# thirdparty/fonts/tex-gyre/GUST-FONT-LICENSE.txt.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/embed_file.cmake")
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_regular.cpp" rg_typeface_rogue_letters_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersMenu-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_menu_regular.cpp" rg_typeface_rogue_letters_menu_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersParty-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_party_regular.cpp" rg_typeface_rogue_letters_party_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersNames-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_names_regular.cpp" rg_typeface_rogue_letters_names_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersTitle-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_title_regular.cpp" rg_typeface_rogue_letters_title_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersFactory-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_factory_regular.cpp"
    rg_typeface_rogue_letters_factory_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/tex-gyre/texgyreheros-bold.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_tex_gyre_heros_bold.cpp" rg_typeface_tex_gyre_heros_bold)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/tex-gyre/texgyreheros-regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_tex_gyre_heros_regular.cpp" rg_typeface_tex_gyre_heros_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_digits_regular.cpp" rg_typeface_rogue_letters_digits_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_tex_gyre_heros_cn_bold.cpp" rg_typeface_tex_gyre_heros_cn_bold)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersLevel-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_level_regular.cpp" rg_typeface_rogue_letters_level_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersColumn-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_column_regular.cpp" rg_typeface_rogue_letters_column_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersMainMenu-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_main_menu_regular.cpp" rg_typeface_rogue_letters_main_menu_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersStory-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_story_regular.cpp" rg_typeface_rogue_letters_story_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersPress-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_press_regular.cpp" rg_typeface_rogue_letters_press_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersWarning-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_warning_regular.cpp" rg_typeface_rogue_letters_warning_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersAttack-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_attack_regular.cpp" rg_typeface_rogue_letters_attack_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersBattle-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_battle_regular.cpp" rg_typeface_rogue_letters_battle_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersGameOver-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_game_over_regular.cpp" rg_typeface_rogue_letters_game_over_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersSuggestions-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_suggestions_regular.cpp" rg_typeface_rogue_letters_suggestions_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersStatus-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_status_regular.cpp" rg_typeface_rogue_letters_status_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersDown-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_down_regular.cpp" rg_typeface_rogue_letters_down_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersShop-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_shop_regular.cpp" rg_typeface_rogue_letters_shop_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersInfinity-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_infinity_regular.cpp" rg_typeface_rogue_letters_infinity_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersMoney-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_money_regular.cpp" rg_typeface_rogue_letters_money_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersLabels-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_labels_regular.cpp" rg_typeface_rogue_letters_labels_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersBigDigits-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_big_digits_regular.cpp" rg_typeface_rogue_letters_big_digits_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersPause-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_pause_regular.cpp" rg_typeface_rogue_letters_pause_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersOperating-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_operating_regular.cpp" rg_typeface_rogue_letters_operating_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersWeapons-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_weapons_regular.cpp" rg_typeface_rogue_letters_weapons_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersTabs-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_tabs_regular.cpp" rg_typeface_rogue_letters_tabs_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersL3-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_l3_regular.cpp" rg_typeface_rogue_letters_l3_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersQuestion-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_question_regular.cpp" rg_typeface_rogue_letters_question_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersQuestions-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_questions_regular.cpp" rg_typeface_rogue_letters_questions_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersBonus-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_bonus_regular.cpp" rg_typeface_rogue_letters_bonus_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersAcquired-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_acquired_regular.cpp" rg_typeface_rogue_letters_acquired_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersSkills-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_skills_regular.cpp" rg_typeface_rogue_letters_skills_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersEndExp-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_end_exp_regular.cpp" rg_typeface_rogue_letters_end_exp_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/rogue-letters/RogueLettersAbilities-Regular.otf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_abilities_regular.cpp" rg_typeface_rogue_letters_abilities_regular)
rg_embed_file("${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/fonts/kenney-input/kenney_input_keyboard_mouse.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_kenney_input_keyboard_mouse.cpp" rg_typeface_kenney_input_keyboard_mouse)
target_sources(roguegalaxy PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_kenney_input_keyboard_mouse.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_menu_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_names_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_party_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_title_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_factory_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_tex_gyre_heros_bold.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_tex_gyre_heros_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_digits_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_tex_gyre_heros_cn_bold.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_story_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_press_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_level_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_column_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_main_menu_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_warning_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_attack_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_battle_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_game_over_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_suggestions_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_status_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_down_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_shop_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_infinity_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_money_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_labels_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_big_digits_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_pause_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_operating_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_weapons_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_tabs_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_l3_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_question_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_questions_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_bonus_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_acquired_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_skills_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_end_exp_regular.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/typeface_rogue_letters_abilities_regular.cpp")
target_include_directories(roguegalaxy PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

# Stricter compiler checks for Dorgenark's own code: this target's files only
# (the generated code, the framework and SDL are other targets and are built as
# before). They are warnings, never errors, so a newer compiler's new warning
# never stops the game's build (the GitHub check of each pull request turns
# them into errors there). The list is in cmake/warnings.cmake, which tests/
# shares.
option(RG_STRICT_WARNINGS "Stricter compiler warnings for Dorgenark's own source files" ON)
if(RG_STRICT_WARNINGS)
    include("${CMAKE_SOURCE_DIR}/cmake/warnings.cmake")
    rg_strict_warnings(roguegalaxy)
    # The framework's headers are its own: their warnings are not ours to fix,
    # so they are read as system headers (needs CMake 3.25; older ones show
    # them, which is harmless).
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.25)
        set_property(TARGET ps2_runtime PROPERTY SYSTEM ON)
    endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # GNU ld reads each archive once, in order: the function table defined in
    # rg_generated_main is first needed by ps2_runtime, listed after it, so the
    # member would never be pulled in. Rescan them as a group.
    target_link_libraries(roguegalaxy PRIVATE
        "$<LINK_GROUP:RESCAN,rg_generated_main,${RG_OVERLAY_LIBS},ps2_runtime>")
else()
    target_link_libraries(roguegalaxy PRIVATE rg_generated_main ${RG_OVERLAY_LIBS} ps2_runtime)
endif()
if(WIN32)
    # update_check.cpp asks GitHub through WinHTTP.
    target_link_libraries(roguegalaxy PRIVATE winhttp)
    # Its manifest makes UTF-8 its code page (roguegalaxy.manifest says why),
    # in a .res file that launcher/make_resources.py writes, as the
    # launcher's below. Python is required: without the manifest the game
    # stops at boot in a folder named in letters the system's code page
    # lacks, which Install.bat no longer turns away.
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    # It needs only the files it names. Otherwise a custom command waits for
    # every library its target links, the runtime with its compiled VU code
    # among them, and every object of a target waits for its custom
    # commands: all of src/ compiled after the last VU shard, at the end of
    # a first build (the shaders did the same before,
    # thirdparty/dq8-gfx/cmake/Dq8Shaders.cmake). CMake 3.27 and later.
    set(rg_depends_explicit_only)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.27)
        set(rg_depends_explicit_only DEPENDS_EXPLICIT_ONLY)
    endif()
    set(rg_game_resources "${CMAKE_CURRENT_BINARY_DIR}/roguegalaxy_resources.res")
    add_custom_command(OUTPUT "${rg_game_resources}"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/launcher/make_resources.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/launcher/dorgenark.ico"
                "${CMAKE_CURRENT_SOURCE_DIR}/roguegalaxy.manifest" "${rg_game_resources}"
        DEPENDS launcher/make_resources.py launcher/dorgenark.ico roguegalaxy.manifest
        ${rg_depends_explicit_only}
        VERBATIM)
    set_source_files_properties("${rg_game_resources}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(roguegalaxy PRIVATE "${rg_game_resources}")
endif()
target_link_libraries(roguegalaxy PRIVATE rg_rcheevos)
target_compile_definitions(roguegalaxy PRIVATE RG_APP_VERSION="${PROJECT_VERSION}")

# The native VU1 programs match the VU1 to the bit, which needs the products
# and sums rounded apart; an -march with FMA would fuse them.
if(NOT MSVC)
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/vu1_native.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/vu0_native.cpp"
                                PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()

# tools/vu1/oracle: replays an RG_VU1_REPLAY recording through VU1 without the
# game, the check for native replacements of the VU1 programs. Not built by
# default: cmake --build build/game --target rg_vu1_oracle
add_executable(rg_vu1_oracle EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/tools/vu1/oracle/rg_vu1_oracle.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/gif_events.cpp"
    "${CMAKE_SOURCE_DIR}/tools/vu1/oracle/native.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/vu1_native.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/native_renderer.cpp")
target_include_directories(rg_vu1_oracle PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/debug" "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/thirdparty/dq8-gfx/src")
target_link_libraries(rg_vu1_oracle PRIVATE ps2_runtime)
# tools/vu1/oracle/vu0_check.cpp: the native VU0 program against the VU0 on
# synthetic inputs. cmake --build build/game --target rg_vu0_check
add_executable(rg_vu0_check EXCLUDE_FROM_ALL
    "${CMAKE_SOURCE_DIR}/tools/vu1/oracle/vu0_check.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/vu0_native.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/native_renderer.cpp")
target_include_directories(rg_vu0_check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(rg_vu0_check PRIVATE ps2_runtime)
# The commit this build is from, for the menu's About window, in
# rg_revision.h: the REVISION file of a release's source archive, which is
# no git checkout (tools/release/source_zip.py), or else git as of the last
# configure. Every build reads REVISION again (cmake/revision_header.cmake),
# as Update.bat writes only the files that changed, which may leave the
# CMake files as they were: the About window then showed the version before
# (2026-11-28). The header changes only with the revision, and only
# graphics.cpp, which shows it, is compiled again. Changed files make git's
# name "-dirty", but not the framework's checkout, which configure always
# changes with patches/ps2recomp (`git describe --dirty` counts that too).
set(RG_REVISION "")
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/REVISION")
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --always
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE RG_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET RESULT_VARIABLE rg_revision_result)
    if(NOT rg_revision_result EQUAL 0)
        set(RG_REVISION "")
    elseif(NOT RG_REVISION STREQUAL "")
        execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no --ignore-submodules=dirty
                        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                        OUTPUT_VARIABLE rg_changed OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT rg_changed STREQUAL "")
            string(APPEND RG_REVISION "-dirty")
        endif()
    endif()
endif()
set(rg_revision_header "${CMAKE_CURRENT_BINARY_DIR}/rg_revision/rg_revision.h")
add_custom_target(rg_revision
    COMMAND "${CMAKE_COMMAND}" "-DREVISION_FILE=${CMAKE_SOURCE_DIR}/REVISION" "-DFALLBACK=${RG_REVISION}"
            "-DHEADER=${rg_revision_header}" -P "${CMAKE_SOURCE_DIR}/cmake/revision_header.cmake"
    BYPRODUCTS "${rg_revision_header}"
    COMMENT "The revision for the About window"
    VERBATIM)
add_dependencies(roguegalaxy rg_revision)
set_property(SOURCE graphics.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/rg_revision")
if(RG_GS_SDLGPU)
    target_link_libraries(roguegalaxy PRIVATE dq8_gfx_sdlgpu dq8_ui)
    target_compile_definitions(roguegalaxy PRIVATE RG_HAS_SDLGPU=1)
endif()
# On Windows the runtime's FFmpeg is DLLs; put them beside the executable.
ps2x_stage_ffmpeg_runtime_dlls(roguegalaxy)

# So do clang's MinGW C++ runtime DLLs, so the game starts without the
# toolchain on PATH (from Explorer or a launcher).
if(MINGW)
    get_filename_component(rg_toolchain_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(dll libc++.dll libunwind.dll libwinpthread-1.dll)
        if(EXISTS "${rg_toolchain_bin}/${dll}")
            add_custom_command(TARGET roguegalaxy POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${rg_toolchain_bin}/${dll}"
                        "$<TARGET_FILE_DIR:roguegalaxy>"
                VERBATIM)
        endif()
    endforeach()
endif()

# The game's own window and file carry the launcher's icon (icon 1, found by
# window_icon.cpp), in the game's .res file above.

# "Dorgenark.exe", the launcher to double-click: debug\Dorgenark.bat's
# work without its terminal (launcher/launcher.c). It goes to the
# repository's folder; the batch file keeps the terminal for the other
# debug\ launchers and for runs from a terminal. Plain C linked statically, so it
# needs no DLL beside it. Its icon and manifest are a .res file that
# launcher/make_resources.py writes and the linker takes as it is (it says
# why not windres), with the Python found for the game's above.
if(WIN32)
    set(rg_launcher_sources launcher/launcher.c)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        set(rg_launcher_resources "${CMAKE_CURRENT_BINARY_DIR}/launcher_resources.res")
        add_custom_command(OUTPUT "${rg_launcher_resources}"
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/launcher/make_resources.py"
                    "${CMAKE_CURRENT_SOURCE_DIR}/launcher/dorgenark.ico"
                    "${CMAKE_CURRENT_SOURCE_DIR}/launcher/launcher.manifest" "${rg_launcher_resources}"
            DEPENDS launcher/make_resources.py launcher/dorgenark.ico launcher/launcher.manifest
            VERBATIM)
        set_source_files_properties("${rg_launcher_resources}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
        list(APPEND rg_launcher_sources "${rg_launcher_resources}")
    endif()
    add_executable(rg_launcher WIN32 ${rg_launcher_sources})
    set_target_properties(rg_launcher PROPERTIES
        OUTPUT_NAME "Dorgenark"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}")
    if(MINGW)
        target_link_options(rg_launcher PRIVATE -static)
    endif()

    # "Install or Update.exe", the window that installs the game and brings it
    # to the newest release (setup/setup.cpp). Only the release's zip needs it,
    # built (tools/release/source_zip.py), so it is built when asked for:
    #   cmake --build build/game --target rg_setup
    if(Python3_Interpreter_FOUND)
        set(rg_setup_font "${PROJECT_SOURCE_DIR}/thirdparty/fonts/rogue-letters/RogueLettersMenu-Regular.ttf")
        set(rg_setup_resources "${CMAKE_CURRENT_BINARY_DIR}/setup_resources.res")
        add_custom_command(OUTPUT "${rg_setup_resources}"
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/launcher/make_resources.py"
                    "${CMAKE_CURRENT_SOURCE_DIR}/launcher/dorgenark.ico"
                    "${CMAKE_CURRENT_SOURCE_DIR}/setup/setup.manifest"
                    "${CMAKE_CURRENT_SOURCE_DIR}/launcher/wordmark.png"
                    "${rg_setup_font}" "${rg_setup_resources}"
            DEPENDS launcher/make_resources.py launcher/dorgenark.ico launcher/wordmark.png setup/setup.manifest
                    "${rg_setup_font}"
            VERBATIM)
        set_source_files_properties("${rg_setup_resources}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
        add_executable(rg_setup WIN32 EXCLUDE_FROM_ALL
            setup/setup.cpp setup/look.cpp setup/disc_look.cpp menu_art.cpp font_trace.cpp "${rg_setup_resources}")
        set_target_properties(rg_setup PROPERTIES OUTPUT_NAME "Install or Update"
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/setup")
        target_compile_definitions(rg_setup PRIVATE UNICODE _UNICODE WINVER=0x0A00 NOMINMAX)
        target_link_libraries(rg_setup PRIVATE gdiplus winhttp ole32 uuid shell32 comdlg32)
        if(MINGW)
            target_link_options(rg_setup PRIVATE -static -s)
        endif()
    endif()
endif()
