// What the SDL GPU backend does with a window it owns: how the game picture
// is fitted into it, and the hook that draws an overlay on top.
#pragma once

#include <atomic>
#include <mutex>
#include <utility>
#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace dq8::gfx {

enum class SdlGpuAspect : uint8_t {
    Auto,     // the game's own Screen Size option: 4:3 or 16:9
    Standard, // 4:3, as on a television
    Wide,     // 16:9
    Native,   // square pixels, the framebuffer's own shape
    Stretch,  // fill the window
};

enum class SdlGpuFilter : uint8_t {
    Sharp,   // nearest to a whole multiple, then smooth to the final size
    Smooth,  // bilinear
    Nearest, // nearest neighbour
    Fsr,     // AMD FSR 1 (EASU then RCAS) when enlarging; Smooth otherwise (Rogue Galaxy: added)
};

// Whether FSR 1 acts on the picture as shown (Rogue Galaxy: added): it needs
// the picture enlarged on both sides, and SPIR-V shaders (not Metal).
enum class SdlGpuFsrState : uint8_t {
    Acts,
    NotEnlarged,
    Unsupported,
    Failed, // its passes failed; tried again when the display options change
};

// What fills the window beside a picture that does not reach its edges
// (Rogue Galaxy: added).
enum class SdlGpuSides : uint8_t {
    Black,
    Blurred, // the picture itself, blurred and darkened, covering the window
    Image,   // the player's image (SdlGpuSideImageLoader), covering the window
};

// The image for SdlGpuSides::Image, as RGBA8 rows: called on the presenting
// thread each time that choice is made; false when there is none, which
// leaves the blurred picture (Rogue Galaxy: added).
using SdlGpuSideImageLoader =
    std::function<bool(uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)>;

struct SdlGpuDisplayOptions {
    SdlGpuAspect aspect = SdlGpuAspect::Auto;
    SdlGpuFilter filter = SdlGpuFilter::Sharp;
    // Whole multiples of the picture's height, so scanlines stay even.
    bool integerScale = false;
    SDL_GPUPresentMode presentMode = SDL_GPU_PRESENTMODE_VSYNC;
    // Shows both display circuits at one origin, which leaves DQ8's one-line
    // deflicker blend a no-op. Off is the PS2's own picture.
    bool removeLineBlend = true;
    // PCSX2's Shade Boost, as the player had it there (Rogue Galaxy: added): brightness,
    // contrast and saturation a touch up, the picture clearer.
    bool colorBoost = true;
    // The whole picture lighter or darker, as a gamma: 50 to 150, 100 the game's own.
    int brightness = 100;
    // GS pixels left off each edge of the picture: the border a game leaves
    // undrawn or half drawn, which a television's overscan hid.
    uint32_t crop = 0u;
    SdlGpuSides sides = SdlGpuSides::Black;
    // FSR 1's sharpening, 0 to 100 (Rogue Galaxy: added): 100 is RCAS at 0
    // stops (the sharpest), 1 at 2 stops, 0 no RCAS at all.
    int fsrSharpness = 70;
    // The picture's quality against its cost (Rogue Galaxy: added). Ambient
    // occlusion: 0 none, 1, 2 finer. Smoothed edges (FXAA). Texture filtering
    // at a slant: up to 1 << level taps. The effects' buffers: 0 the
    // console's size, 1 twice it, 2 four times.
    int ambientOcclusion = 1;
    bool smoothEdges = true;
    int textureFiltering = 2;
    int effects = 1;
    // Over the 3D scene only (scene_finish.frag): sharpening, 0 off, 1 low, 2 high.
    int sharpening = 1;
    // Worked out from the scene's depth: what water mirrors, shadows up close, and the light
    // surfaces throw on each other (scene_light.frag). These and the new look below start off:
    // they are experimental (ui/effects_start_logic.h).
    bool reflections = false, closeShadows = false, softLight = false, lightShafts = false;
    // How strong those are (Rogue Galaxy: added): 0 Natural (as in 0.7.0), 1 Rich, 2 Bold.
    int effectsStrength = 1;
    // The effects' surfaces from the scene's own triangles (native_meshes.cpp drawSurface),
    // not from its depth; the settings file's effects_surface_pass = 0 puts back the depth's,
    // as before. No row of its own: a way back if the new surfaces show something wrong.
    bool surfacePass = true;
    // How deep the sun's shadow is from the game's own light (plan step 4); effects_light_shadow
    // = 0 puts back the one fixed shade colour, as before.
    bool lightShadow = true;
    // Plan step 5 undone (effects_old_gates = 1): the sun map's depth about the camera's eye
    // again, exactly as before; 0: about the party's leader.
    bool oldGates = false;
    // What the sun's shadows know of a place no longer follows the camera (place_logic.h). Each
    // has its way back in the settings file, as before when changed:
    // effects_place_memory = 0: a caster known by what the camera left of it, forgotten at every
    // camera cut, and the sun's way guessed from the party's leader.
    bool placeMemory = true;
    // effects_roof_sticks = 0: a roof is what is drawn over the camera now, holes and all.
    bool roofSticks = true;
    // effects_place_scan = 0: ceilings and casters are known only once the camera has seen them.
    bool placeScan = true;
    // effects_open_sky = 0: with the party under a roof the outdoors seen from there has no sun either.
    bool openSky = true;
    // effects_water_shade = 0: water takes a shadow as the ground does.
    bool waterShade = true;
    // effects_small_depth = 0: the occlusion and the light read the whole depth, at 5x too.
    bool smallDepth = true;
    // effects_water_edges = 0: the waves over what the water mirrors are told from everything near
    // on the picture, people and piers too, as before.
    bool waterEdges = true;
    // effects_screen_gate = 1: the shadows fade by how much of the picture the sun reaches,
    // also where the party's leader and the roofs are known.
    bool screenGate = false;
    // effects_cloth_shadow = 0: Salgin's torn cloths over the plaza cast no shadow.
    bool highCloths = true;
    // Surface Detail (detail_logic.h): 0 off, 1 fine grain on what the place is built of, 2 and
    // bumps from its textures, 3 and whole stones and grooves, 4 and their small shadows. With
    // the native renderer and the surface pass.
    int surfaceDetail = 0;
    // The new look past it, all with the native renderer and the surface pass:
    // Plants (grass_logic.h): 0 off, 1 few to 4 thick and far; and leaves that sway.
    int grass = 0;
    // What water shows (scene_finish.frag): 0 as before, 1 finer waves, 2 and a light shore, 3 and
    // the sun's glints, 4 and its light on the bottom.
    int waterDetail = 0;
    // Plates and machines of the place itself mirror a little (material_logic.h).
    // 0 off, 1 faint to 4, where rough metal mirrors softly.
    int metalShine = 0;
    // Fires light who stands by them (fire_logic.h): 0 off, 1 light, 2 and their shadows,
    // 3 and sparks, 4 more of them.
    int fireLight = 0;
    // The sky (sky_logic.h): 0 as before, 1 drifting clouds, 2 and their shadows, 3 birds,
    // butterflies, dust, falling leaves and blown sand too, 4 more of them.
    int skyLife = 0;
    // Rounder Shapes: 0 off; people and the world made of more, curved triangles (round_logic.h).
    int rounderShapes = 0;
    // The living world (living_logic.h): 0 off, 1 each region's own dust and light, 2 and its animals,
    // steam and mist, 3 and the wisps' light, 4 more of all.
    int livingWorld = 0;
    // How far a moving camera smears the picture (scene_blur.frag): 0 off to 3.
    int motionBlur = 0;
    // effects_mipmaps = 0: what is far reads the whole textures, as before, and blinks
    // (mip_logic.h). No row of its own: it is a mend, not a look.
    bool mipmaps = true;
    // effects_water_mirror = 0: the water mirrors only what the picture itself shows, as before,
    // so what it mirrors goes as the camera tilts away from it (native_meshes.cpp drawMirror).
    bool waterMirror = true;
    // effects_see_through = 0: what the game has faded out before the camera, and is hardly to be
    // seen, has occlusion, soft light and shadows laid on it again (surface_logic.h faint).
    bool seeThrough = true;
    // The effects on the surface under the game's fog (plan step 3): the fog taken out first and
    // put back after, so shadows and occlusion fade with it exactly; effects_fog_undo = 0: as before.
    bool fogUndo = true;
    bool operator==(const SdlGpuDisplayOptions &) const = default;
};

// Whether the scene last finished has the sun's shadows, which the game's own would double.
bool sunShadowsShown();

// How the scene now drawn is seen, for what is worked out from its depth
// (Rogue Galaxy: added): a point `distance` away has z = a + b / distance in
// the GS's depth buffer; focal lengths and the middle in the frame's GS
// pixels. Any thread; the game says it for each scene it draws, just before
// the marker sprite that ends the scene: 1 pixel, untextured, blended, of
// this colour at alpha 0, which is not drawn.
struct SdlGpuSceneView {
    float a = 0.0f, b = 0.0f;
    float focalX = 0.0f, focalY = 0.0f;
    float centreX = 0.0f, centreY = 0.0f;
    // The view's right, down and ahead in the world, and where it looks from.
    float axes[9] = {};
    float eye[3] = {};
    float sun[3] = {}; // the way to it in the world; 0, 0, 0: none here
    // The party's leader in the world, when the game's sun was measured from them: the sun's
    // shadow maps are laid about this place, not about where the camera looks.
    float focus[3] = {};
    bool hasFocus = false;
    bool sky = false;        // the map has one: there is a sun, or a roof hides it
    bool scene = false;      // a story scene plays: people stand close to the camera
    float sunShare = 1.0f; // how much of it there is: less as one walks in under a roof
    float skyShare = 0.0f; // and what lies under the open sky has this much at least, whatever hangs over the party
    // Level water, as rectangles of the world seen from above, the nearest first.
    struct Water {
        float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f, y = 0.0f;
    };
    static constexpr int kMostWaters = 8;
    Water waters[kMostWaters];
    int waterCount = 0;
    // The fires that light who stands by them (src/scene_fires.cpp, fire_logic.h).
    struct Fire {
        float at[3] = {}, radius = 0.0f, bright = 0.0f;
        float colour[3] = {1.0f, 0.60f, 0.26f};
        int what = 0; // fire_logic.h LightKind
    };
    static constexpr int kMostFires = 4;
    Fire fires[kMostFires];
    int fireCount = 0;
    // The roof test's last whole round (scene_surfaces.cpp roofed), for the scene recording only:
    // how many of its nine places had something over them, had anything at all, were shaded toward
    // the sun; its answer; each place's height of collision and of drawn ceiling over it (0 none);
    // and where it was asked about. -1 covered: not asked yet.
    int roofCovered = -1, roofAny = 0, roofShaded = 0;
    bool roofAnswer = false;
    float roofHigh[9] = {}, roofDrawn[9] = {}, roofAt[3] = {};
};
void setSceneView(const SdlGpuSceneView &view);
// How far over the camera the lowest ceiling drawn is, at nine places around it (the last one
// straight above, the others 6 m away); 0: none. Asked of the scene's models, a place a frame.
inline std::atomic<float> g_drawnOver[9];
// The same from the ceilings remembered of the place (effects_roof_sticks), around g_roofAt: the
// party's leader, a little over the head; below 0: none, and behind a wall. g_roofKnown: it is
// asked. A place a frame.
inline std::atomic<float> g_roofOver[9];
inline std::atomic<bool> g_floorKnown{false}; // the ground below that place was drawn, and is remembered
inline std::atomic<float> g_roofAt[3];
// Who stands where, for the shadows by the fires: x, z, the feet and how wide, the nearest first.
// Written as the scene ends and read right after, by the thread that draws.
inline constexpr int kFirePeople = 8;
inline float g_firePeople[kFirePeople][4]{};
inline int g_firePeopleCount = 0;
// The lamps of the place the renderer has found by their pictures (native_living.cpp), the nearest first.
struct LampSeen {
    float at[3], size, colour[3];
};
inline std::mutex g_lampsLock;
inline std::vector<LampSeen> g_lampsSeen;
// The living world's level as it is set, which block of the map the party is in (-1: not known), and
// how bright the place is painted.
inline std::atomic<int> g_livingWorld{0}, g_blockNow{-1};
inline std::atomic<float> g_airLight[3]{1.0f, 1.0f, 1.0f};
inline std::atomic<bool> g_firesWanted{false}; // fire_light is on: the game's list is read
inline std::atomic<bool> g_roofKnown{false}, g_roofSticks{true}, g_placeMemory{true}, g_highCloths{true}, g_seeThrough{true}, g_placeScan{true}, g_openSky{true}, g_waterShade{true}, g_smallDepth{true}, g_waterEdges{true};
// effects_open_sky: how many spots about the leader lie under the sky (place_logic.h RoofMap);
// asked for while something hangs over them.
inline std::atomic<int> g_openSpots{0};
inline std::atomic<bool> g_roofMapped{false};
// How often the renderer has forgotten what it kept of a place, for coming to another.
inline std::atomic<uint32_t> g_placeForgotten{0u};
// How often the leader stood elsewhere all at once (place_logic.h leaderTrip): forget the last place.
inline std::atomic<uint32_t> g_placeTrips{0u};
// Whether the game has made a trip since `heard` was last asked (place_logic.h leaderTrip).
inline bool tripMade(uint32_t &heard)
{
    const uint32_t now = g_placeTrips.load(std::memory_order_relaxed);
    return std::exchange(heard, now) != now;
}
// RG_SUN_LOG: the processor's time for the ceilings and the kept casters, in microseconds.
inline std::atomic<uint32_t> g_ceilingMicros{0u}, g_keepMicros{0u};
// The water's mirror: the same time, and what it drew last, of the frame and of what is kept.
inline std::atomic<uint32_t> g_mirrorMicros{0u}, g_mirrorDrawn{0u}, g_mirrorKept{0u};
// Where the party is, planet << 16 | area.
inline std::atomic<uint32_t> g_placeNow{0u};
// In a story scene the same toward the sun, at any distance: how far the way to it goes sideways
// for each unit up (both 0: not asked), and what it meets.
inline std::atomic<float> g_sunwardX{0.0f}, g_sunwardZ{0.0f};
// The game's own light on its lit characters (vu1_native.cpp, plan step 4): the sun's colour
// (the brightest of its four directional lights) then the ambient, in the VU's units, from the
// lit draw with the brightest sun since the renderer last took it; g_gameLightBest is that sun's
// brightness, below 0 when none was seen.
inline std::atomic<float> g_gameLight[6]{};
inline std::atomic<float> g_gameLightBest{-1.0f};
inline std::atomic<float> g_drawnSunward[9];
inline constexpr uint8_t kSceneEndMark[3] = {0x5Bu, 0x33u, 0xC7u};

// What the finished scene shows in place of the picture, to see one effect by itself (Rogue
// Galaxy: added): 0 the picture as it is. Chosen with RG_EFFECTS_VIEW (a name or a number) at
// the start, and Ctrl+F3 in the game goes to the next. Nothing changes while it is 0.
enum class EffectsView : int {
    Off,
    Sun,       // where a shadow may lie (red), the shadows (green), the shafts (blue): RG_SUN_ALONE's
    Occlusion, // ambient occlusion, white open
    Room,      // how far the sun's shadow may lie on each pixel, from depth
    Shadow,    // the sun's shadow alone, white shaded
    SunMap,    // the sun map's fine box (green), wide box (blue), off both (red), darker in shadow
    Shafts,    // the light shafts
    Bounce,    // the soft light thrown back
    Shine,     // what mirrors (metal and glass)
    Water,     // where a water level lies under the pixel (cyan)
    Gates,     // the whole frame's gates: the sun seen (red), the roof share (green), not blown out (blue)
    Normals,   // the surface pass's normals in the view (x red, y green, z blue); black: none, the depth's used
    NormalGap, // how far the surface pass's normal is from the depth's: black 0, mid grey 5 degrees, white 10+
    Fog,       // the surface pass's fog factor: white no fog, black all fog; red: none
    ShadeRatio, // what a shadow leaves of each colour here, from the game's light (step 4); grey: the fixed shade
    Detail,     // Surface Detail alone: mid grey nothing, darker and lighter as it changes the picture
    Kinds,      // what things are made of (material_logic.h): grass green, leaves dark green, water blue, metal white, worn grey, our blades yellow, people red
    Form,       // the light and shade by the way each surface faces, alone: mid grey nothing
    Count,
};
inline std::atomic<int> g_effectsView{0};
inline const char *effectsViewName(int view) {
    static const char *const names[] = {"off", "sun", "occlusion", "room", "shadow", "sunmap",
                                        "shafts", "bounce", "shine", "water", "gates",
                                        "normals", "normalgap", "fog", "shaderatio", "detail", "kinds", "form"};
    return view >= 0 && view < int(EffectsView::Count) ? names[view] : "off";
}
// The sun's casters at the last sun map (native_meshes.cpp): drawn by the game this frame,
// kept from before, kept and drawn because their shadow meets the picture, and let go since
// the place began, as moved or gone (standing_logic.h).
inline std::atomic<uint32_t> g_castersDrawn{0u}, g_castersKept{0u}, g_castersNeeded{0u}, g_castersLetGo{0u};
// Surface Detail's own numbers, for trying others in the game (the script's "detailtune"): how
// strong the grain is, how deep the bumps, the grain's cells to a texel, and how many texels to a
// pixel there must be for bumps (fewer: one texel is a blot on the screen); then how much whole
// stones and frames count beside the scratches, and how dark the grooves between them are.
inline std::atomic<float> g_detailTune[6]{0.10f, 3.0f, 4.0f, 0.015f, 0.9f, 0.25f};
// The new look's numbers, for trying others in the game (the script's "looktune NAME value").
enum class LookTune : int {
    GrassHeight, // a blade's, in the game's units (20 to a metre)
    GrassMany,   // times the clumps each level has
    GrassFar,    // times how far they reach
    GrassWind,   // times how far they lean
    LeafSway,    // times how far leaves move
    Waves,       // times how much finer waves break what water mirrors
    Glints,      // the sun's sparks on water
    Shore,       // the light line where water meets the land
    Metal,       // times how much the place's metal mirrors
    Fire,        // how bright a fire's light is on who stands by it
    FireShade,   // how dark the shadows it throws are
    Clouds,      // how far the clouds show
    CloudShade,  // how dark their shadows are
    Life,        // times how many birds, butterflies and motes
    Form,        // times how much light and shade each surface takes by the way it faces
    Wide,        // how dark the wide shade between big things is (scene_ao.frag)
    Edge,        // how much its edges catch the light, and its corners the dark
    Living,      // times how much each region has of its own
    Mist,        // how thick the mist on a dungeon's floor is
    Mood,        // how much of a place's own tint its light takes
    Lamp,        // how bright a lamp's light is on who stands by it
    Blur,        // times how far a moving camera smears the picture
    Count,
};
inline std::atomic<float> g_lookTune[int(LookTune::Count)]{9.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                                           0.35f, 1.0f, 0.55f, 0.45f, 0.75f, 0.30f, 1.0f, 1.0f, 2.8f, 1.0f, 1.5f, 1.7f, 2.0f, 1.15f, 1.0f};
inline float lookTune(LookTune which) { return g_lookTune[int(which)].load(std::memory_order_relaxed); }
inline const char *lookTuneName(int which) {
    static const char *const names[] = {"grassheight", "grassmany", "grassfar", "grasswind", "leafsway", "waves", "glints",
                                        "shore", "metal", "fire", "fireshade", "clouds", "cloudshade", "life", "form", "wide", "edge",
                                        "living", "mist", "mood", "lamp", "blur"};
    static_assert(sizeof(names) / sizeof(names[0]) == size_t(LookTune::Count));
    return which >= 0 && which < int(LookTune::Count) ? names[which] : "";
}
// The surface pass's draws at the last scene end (native_meshes.cpp drawSurface); -1: off or
// failed, the depth's normals used.
inline std::atomic<int> g_surfaceDraws{-1};

struct SdlGpuRect {
    uint32_t x = 0u, y = 0u, width = 0u, height = 0u;
    bool operator==(const SdlGpuRect &) const = default;
};

// Where the game picture goes in a window of the given size. gameWidescreen
// is the game's own setting for Auto: 1 for 16:9, 0 for 4:3, -1 unknown; 2 for a
// screen drawn for 4:3 even in the wide mode, which Wide shows at 4:3 too.
SdlGpuRect sdlGpuDisplayRect(const SdlGpuDisplayOptions &options, uint32_t sourceWidth,
                             uint32_t sourceHeight, uint32_t windowWidth, uint32_t windowHeight,
                             int gameWidescreen);
// The shape of a window a game drawn for a wide screen fills under Auto:
// the window's own, from 4:3 to 32:9.
double sdlGpuWideAspect(uint32_t windowWidth, uint32_t windowHeight);

// The aspect ratio the picture is shown at, before fitting.
double sdlGpuDisplayAspect(const SdlGpuDisplayOptions &options, uint32_t sourceWidth,
                           uint32_t sourceHeight, uint32_t windowWidth, uint32_t windowHeight,
                           int gameWidescreen);

// Drawn over the game in the window. Every call comes from the thread that
// owns the window.
class SdlGpuOverlay {
public:
    virtual ~SdlGpuOverlay() = default;
    // True when the event is the overlay's own; the game does not see it.
    virtual bool handleEvent(const SDL_Event &event) = 0;
    // Called once a pump, after its events, to read what the controllers hold now
    // (Rogue Galaxy: added).
    virtual void afterEvents() {}
    // Records the overlay into `target`, which already holds the game picture.
    virtual void render(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, uint32_t width,
                        uint32_t height) = 0;
    // True while the overlay needs frames even when the game shows none.
    virtual bool wantsFrames() = 0;
    // True while the game must read an idle pad.
    virtual bool capturesInput() const = 0;
    // A texture of the overlay's, w by h, to have the game's picture in as well before
    // render(), or null (Rogue Galaxy: added). `width` by `height` is the picture's size in
    // the window.
    virtual SDL_GPUTexture *previewTarget(uint32_t, uint32_t, SDL_GPUTextureFormat, uint32_t &, uint32_t &) {
        return nullptr;
    }
};

struct SdlGpuCapture {
    std::vector<uint8_t> rgba;
    uint32_t width = 0u;
    uint32_t height = 0u;
};
using SdlGpuCaptureCallback = std::function<void(SdlGpuCapture capture)>;

// Gives a window the project's icon where it has to come from the window, as
// on Linux. Windows and macOS already show the executable's or the bundle's.
void setWindowIcon(SDL_Window *window);

} // namespace dq8::gfx
