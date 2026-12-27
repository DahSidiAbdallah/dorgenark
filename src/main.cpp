// Dorgenark, a Rogue Galaxy port: boots the recompiled SCUS_974.90 on the PS2Recomp
// runtime.
//
//   roguegalaxy [path/to/SCUS_974.90]
//
// The ELF must sit in an extracted disc tree (python setup.py extract): the
// runtime serves cdrom0: from the ELF's folder. Without an argument the ELF is
// looked up as disc/SCUS_974.90 under the current directory.

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>

#include "debug/call_trace.h"
#include "debug/crash_report.h"
#include "debug/hw_watch.h"
#include "debug/input_script.h"
#include "debug/pos_trace.h"
#include "debug/burning_strike.h"
#include "debug/challenge.h"
#include "debug/encounter.h"
#include "debug/force_return.h"
#include "debug/jump_trace.h"
#include "debug/sampler.h"
#include "debug/selftest.h"
#include "debug/stall_watch.h"
#include "overlay/overlay_manager.h"
#include "flip_pacing.h"
#include "graphics.h"
#include "movie_audio.h"
#include "libc_rand.h"
#include "lip_sync.h"
#include "loading_screen.h"
#include "art_fixes.h"
#include "battle_rates.h"
#include "factory_autobuild.h"
#include "insect_care.h"
#include "insect_team.h"
#include "battle_hints.h"
#include "gun_reload.h"
#include "landing_marker.h"
#include "quarry_line.h"
#include "bounty_hints.h"
#include "revelation_storage.h"
#include "alchemax_preview.h"
#include "alchemax_almanac.h"
#include "items_menu.h"
#include "menu_equip.h"
#include "mouse_control.h"
#include "ally_sense.h"
#include "party_tactics.h"
#include "pc_saves.h"
#include "transporter_save.h"
#include "companion_talk.h"
#include "keep_items.h"
#include "field_pace.h"
#include "smooth_move.h"
#include "lock_on.h"
#include "battle_feel.h"
#include "combo_routes.h"
#include "help_sheets.h"
#include "menu_rows.h"
#include "roaming.h"
#include "static_pieces.h"
#include "button_glyphs.h"
#include "camera_view.h"
#include "mouse_camera.h"
#include "dc_balance.h"
#include "dev_tools.h"
#include "draw_distance.h"
#include "free_camera.h"
#include "instant_text.h"
#include "skip_ability_scene.h"
#include "full_map.h"
#include "achievements.h"
#include "Stubs/SIF.h"
#include "text_language.h"
#include "typeface_letters.h"
#include "voice_language.h"
#include "sharp_letters.h"
#include "map_chests.h"
#include "native_renderer.h"
#include "hud_size.h"
#include "inventory.h"
#include "save_anywhere.h"
#include "opening.h"
#include "pcm_mixer.h"
#include "modern_controls.h"
#include "square_minimap.h"
#include "scene_blur.h"
#include "scene_fires.h"
#include "scene_surfaces.h"
#include "transporter_reward.h"
#include "prompt_regions.h"
#include "widescreen.h"
#include "quick_scenes.h"
#include "scene_timing.h"
#include "settings_pages.h"
#include "shop_prices.h"
#include "step_fixes.h"
#include "factory_sixty.h"
#include "native_capture.h"
#include "native_effects.h"
#include "vif1_thread.h"
#include "vu0_flags.h"
#include "vu0_native.h"
#include "watchdog.h"
#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_native_iop.h"

namespace
{

// Guest RAM layout. The entry code calls SetupThread with the main stack at
// 0x01FD0000..0x02000000 and SetupHeap(0x00528200, -1); on hardware the heap
// then runs up to that stack, and the game sizes its main memory stack (one
// 24.7 MB memalign, mgCMemory at 0x4A6FA0) to nearly all of it. The runtime's
// default heap end, 0x01F00000, is too low: that memalign fails, the game
// carries on with a null base and its first clear wipes RAM from address 0.
//
// The runtime also carves 16 KB stacks for guest callbacks down from the top
// of RAM, which is the main stack, keeps a small heap of its own for HLE
// buffers, and has fixed pools for its RPC packets, dummy RPC servers, TLS
// and boot mode blocks (patch 0045 moved them from 0x01F00000-0x01F31000,
// inside the game heap, where a CallRpc wrote into a file the game had
// loaded there; issue #103). So:
//   0x00020000..0x00070000  the transporters' autosave's heap (transporter_save.cpp)
//   0x00070000..0x00076000  a talk's wall test (companion_talk.cpp)
//   0x00082000..0x00082028  the game's own alarm patch, copied there as it starts
//   0x00082040..0x000CF000  runtime heap (EE kernel space, unused here)
//   0x000CF000..0x00100000  runtime pools (kRpcPacketPoolBase and the rest)
//   0x00528200..0x01F80000  game heap (EndOfHeap returns the end)
//   0x01F80000..0x01FD0000  runtime callback stacks (20 of them)
//   0x01FD0000..0x02000000  main thread stack
// The heap end cannot go lower: at 0x01F50000 the game's big memalign
// failed again and the boot died with every file path empty (2026-10-19).
// The game does use the top of its heap (the scene after Mother's first
// form loads motions up to 0x01F11AA0). The callback stacks once went down
// to 0x01F70000 (24 stacks, after a return to the title): the runtime kept
// one per thread and depth until the thread was deleted. Patch 0047 gives
// each back when its callback returns, and the floor set below keeps them
// out of the heap: needing more than 20 at once, the runtime would stop
// with "EE invocation stack space exhausted" instead.
constexpr uint32_t kMainStackBottom = 0x01FD0000u;
constexpr uint32_t kGuestHeapEnd = 0x01F80000u;
// Not from 0x80000: at its start the game copies a kernel patch of its own to 0x80082000
// (InitAlarm, 0x120E68: 0x28 bytes), over whatever had been given that memory (three of the
// Items screen's hints went blank so, 2026-12-16).
constexpr uint32_t kRuntimeHeapBase = 0x00082040u;
constexpr uint32_t kRuntimeHeapEnd = 0x000CF000u; // the runtime pools sit above it (patch 0045)

bool configureMemory(PS2Runtime &runtime)
{
    // Moves the callback stacks below the main stack: they are bumped down
    // from the top, so taking the top first leaves them under it.
    if (runtime.reserveAsyncCallbackStack(PS2_RAM_SIZE - kMainStackBottom) == 0u)
    {
        std::fprintf(stderr, "[rg] could not reserve the main stack area\n");
        return false;
    }
    runtime.setAsyncCallbackStackFloor(kGuestHeapEnd);
    runtime.setGuestHeapCeiling(kGuestHeapEnd);
    runtime.configureGuestHeap(kRuntimeHeapBase, kRuntimeHeapEnd);
    return true;
}

// The game frees IOP memory through sceSifFreeIopHeap (0x11E9C8) and
// sceSifFreeSysMemory (0x11EA40); recompiled as they are, their RPC never
// reached the runtime's IOP heap, which filled up over a long session. They
// go to the runtime's own versions, as the other sceSif calls do (from the
// Deck Galaxy fork, 39edf83). Here and not as stubs in config/.../main.toml,
// which would ask every player for a full recompile.
namespace
{
void sifFreeIopHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    ctx->pc = getRegU32(ctx, 31);
    ps2_stubs::sceSifFreeIopHeap(rdram, ctx, runtime);
}

void sifFreeSysMemory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    ctx->pc = getRegU32(ctx, 31);
    ps2_stubs::sceSifFreeSysMemory(rdram, ctx, runtime);
}
} // namespace

std::filesystem::path elfPath(int argc, char **argv)
{
    if (argc >= 2 && argv[1][0] != '\0')
    {
        return argv[1];
    }
    return std::filesystem::current_path() / "disc" / "SCUS_974.90";
}

int run(int argc, char **argv)
{
    const std::filesystem::path elf = elfPath(argc, argv);
    if (!std::filesystem::is_regular_file(elf))
    {
        std::fprintf(stderr,
                     "[rg] %s not found. Pass the ELF of your extracted disc "
                     "(python setup.py extract), e.g. roguegalaxy disc/SCUS_974.90\n",
                     elf.string().c_str());
        return 1;
    }

    PS2Runtime runtime;
    rg::graphics::Setup graphics(runtime);
    if (!runtime.initialize("Dorgenark " RG_APP_VERSION))
    {
        std::fprintf(stderr, "[rg] PS2Runtime::initialize() failed\n");
        return 1;
    }
    // The disc's sound drivers (SCE libsd/sdrdrv and the Sound Kit, the same
    // set DQ8-Recompiled runs) load onto the runtime's emulated IOP with an
    // SPU2, so the game's libsdr and sound RPCs reach their real code. Audio
    // starts when the game's sceSifLoadModule loads the first of them.
    // RG_MUTE=1 silences the output; the IOP still runs, the game waits on it.
    ps2_native_iop::setModules(runtime, {"LIBSD.IRX", "SDRDRV.IRX", "MODHSYN.IRX", "MODMIDI.IRX",
                                         "MODMSIN.IRX", "SKSOUND.IRX", "SKHSYNTH.IRX", "SKMIDI.IRX",
                                         "SKMSIN.IRX", "PCMPLAY.IRX"});
    // PCMPLAY's mixing loop runs in C++, where its code is the disc's.
    rg::pcm_mixer::install(runtime);
    if (const char *mute = std::getenv("RG_MUTE"); mute && *mute && *mute != '0')
    {
        ps2_native_iop::setVolume(0.0f);
    }
    graphics.install(runtime);
    if (!runtime.loadELF(elf.string()))
    {
        std::fprintf(stderr, "[rg] PS2Runtime::loadELF(%s) failed\n", elf.string().c_str());
        return 1;
    }
    // RG_MC0_DIR=path puts the memory card in another folder (mc1 is its
    // sibling, as with disc/mc0). The benchmarks run on a copy holding only
    // the save they load: a second save of the player's changes what the
    // scripted load menu picks, and with it every reference frame.
    if (const char *mc0 = std::getenv("RG_MC0_DIR"); mc0 && *mc0)
    {
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        paths.mcRoot = std::filesystem::absolute(mc0).lexically_normal();
        PS2Runtime::setIoPaths(paths);
    }
    // RG_EE_TIME_SLICES=1: the threads of one priority take turns by time
    // again, as before the fix of the walls missing after a load (the loading
    // screen's thread set up memory the main one was building a map mesh in).
    if (const char *slices = std::getenv("RG_EE_TIME_SLICES"); slices && *slices && *slices != '0')
    {
        runtime.eeScheduler().setTimeSlices(true);
    }
    // After loadELF(): it sets the defaults these override, and fills the
    // function table the hooks replace entries of.
    if (!configureMemory(runtime) || !rg::overlay::install(runtime))
    {
        return 1;
    }
    rg::graphics::installFlipHook(runtime);
    rg::vif1::install(runtime);
    rg::timing::install(runtime);
    rg::steps::install(runtime);
    rg::factory60::install(runtime);
    rg::libc::install(runtime);
    rg::vu0::install(runtime);
    rg::vu0native::install(runtime);
    rg::movie::install(runtime);
    rg::loading::install(runtime);
    rg::widescreen::install(runtime);
    rg::moderncontrols::install(runtime);
    rg::squareminimap::install(runtime);
    rg::sceneblur::install(runtime);
    rg::surfaces::install(runtime);
    rg::fires::install(runtime);
    rg::transporterreward::install(runtime);
    rg::prompts::setMemory(runtime.memory().getRDRAM());
    rg::hudsize::install(runtime);
    rg::saveanywhere::install(runtime);
    rg::inventory::install(runtime);
    rg::buttons::install(runtime);
    rg::artfix::install(runtime);
    rg::opening::install(runtime);
    rg::devtools::install(runtime);
    rg::mousecontrol::install(runtime);
    rg::cameraview::install(runtime);
    rg::mousecamera::install();
    rg::drawdistance::install(runtime);
    rg::battlerates::install(runtime);
    rg::keepitems::install(runtime);
    rg::factoryautobuild::install(runtime);
    rg::insectcare::install(runtime);
    rg::battlehints::install(runtime);
    rg::gunreload::install(runtime);
    rg::landingmarker::install(runtime);
    rg::quarryline::install(runtime);
    rg::bountyhints::install(runtime);
    rg::revelationstorage::install(runtime);
    rg::alchemaxpreview::install(runtime);
    rg::alchemaxalmanac::install(runtime);
    rg::itemsmenu::install(runtime);
    rg::menuequip::install(runtime);
    rg::partytactics::install(runtime);
    rg::allysense::install(runtime);
    rg::pcsaves::install(runtime);
    rg::transportersave::install(runtime);
    rg::companiontalk::install(runtime);
    rg::fieldpace::install(runtime);
    rg::smoothmove::install(runtime);
    rg::lockon::install(runtime);
    rg::battlefeel::install(runtime);
    rg::comboroutes::install(runtime);
    rg::helpsheets::install(runtime);
    rg::menurows::install(runtime);
    rg::insectteam::install(runtime);
    rg::roaming::install(runtime);
    rg::pieces::install(runtime);
    rg::shopprices::install(runtime);
    rg::instanttext::install(runtime);
    rg::skipabilityscene::install(runtime);
    rg::fullmap::install(runtime);
    rg::achievements::setExecutable(elf.string());
    if (!runtime.replaceFunction(0x0011E9C8u, &sifFreeIopHeap) ||
        !runtime.replaceFunction(0x0011EA40u, &sifFreeSysMemory))
    {
        std::fprintf(stderr, "[rg] the IOP heap's frees are not in the function table\n");
    }
    rg::voicelanguage::install(runtime);
    rg::lipsync::install(runtime);
    rg::letters::install(runtime);
    rg::dcbalance::install(runtime);
    rg::textlanguage::install(runtime);
    // After the text language: its hook on the pack lookup renames the font
    // pages first.
    rg::typeface::install(runtime);
    rg::mapchests::install(runtime);
    rg::freecamera::install(runtime);
    rg::settingspages::install(runtime);
    rg::quickscenes::install();
    rg::watchdog::install(runtime);
    // Read here, after the menu's settings and before anything native sets
    // itself up, so the whole run sees one answer.
    if (rg::nativerenderer::enabled())
        std::fprintf(stderr, "[rg] native renderer on\n");
    // The native pipeline's game hooks, with it on.
    rg::nativecapture::install(runtime);
    rg::nativefx::install(runtime);
    // A hook in place of CharaGaugeReset: below RG_FORCE_RETURN and RG_TRACE,
    // which then still see that function's calls.
    rg::debug::installForcedBurningStrike(runtime);
    // After the game's hooks, so a forced function another one replaced runs
    // through it, and before RG_TRACE, so a traced call that returns at once
    // shows the forced answer (an unwound one gets it later, at its resume).
    rg::debug::installForceReturn(runtime);
    rg::debug::installCallTrace(runtime);
    rg::debug::installHardwareWatch(runtime);
    rg::debug::installPosTrace(runtime);
    rg::debug::installJumpTrace(runtime);
    rg::debug::installForcedEncounter(runtime);
    rg::debug::installForcedChallenge(runtime);
    rg::debug::startInputScript();
    rg::debug::startSampler();
    rg::debug::startStallWatch(runtime);
    std::printf("[rg] booting %s\n", elf.string().c_str());
    std::fflush(stdout);

    runtime.run();
    rg::watchdog::shutdown();
    rg::debug::stopSampler();
    rg::debug::stopStallWatch();
    rg::vif1::shutdown();

    std::printf("[rg] runtime stopped after %u overlay load(s), resident: %s\n",
                rg::overlay::loadCount(), rg::overlay::residentName());
    // The most callback stacks in use at once (the pool's lowest point; the
    // floor keeps it between kGuestHeapEnd and the main stack), for a
    // player's log.
    std::printf("[rg] runtime callback stacks: at most %u of %u in use at once\n",
                (kMainStackBottom - runtime.asyncCallbackStackTop()) / 0x4000u,
                (kMainStackBottom - kGuestHeapEnd) / 0x4000u);
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    int status = 1;
    // Redirected to a file (the launchers), stdout is fully buffered, and
    // a crash or a killed process loses its last lines.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    rg::debug::installCrashReport();
    try
    {
        if (!rg::debug::runSelfTestIfRequested(status))
        {
            status = run(argc, argv);
        }
    }
    catch (const std::exception &e)
    {
        std::fprintf(stderr, "[rg] fatal: %s\n", e.what());
    }
    std::fflush(stdout);
    std::fflush(stderr);
    // Guest threads may still be parked inside the runtime; skip their
    // destructors the way the framework's own runner does.
    std::_Exit(status);
}
