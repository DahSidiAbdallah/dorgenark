#pragma once

// The scene recording (Rogue Galaxy: added), for finding what the effects get wrong from the
// game's own data, away from the game. Only with RG_RECORD=1 at the start: then Home starts a
// recording and Home again stops it (End and the keypad's 7 do the same, for keyboards without Home) (it stops by itself after 15 seconds). It reads and writes
// files; it changes nothing that is drawn. Without RG_RECORD nothing here runs and no key is
// taken.
//
// A recording is a folder, build/recordings/rec-<date>-<time>/:
//   frames.jsonl   one line a frame from the native renderer: the camera, every scene draw (its
//                  geometry by hash, place, texture, material), the sun's map, the kept casters
//                  and those let go, and why
//   finish.jsonl   one line a frame from the effects: the scene view (sun, leader, roof test),
//                  every pass's uniforms, which effects ran, the game's light and fog
//   geometry.bin   each piece of geometry once: "GEOM", hash, counts, positions and uvs, indices
//   textures.bin   each texture and palette a caster uses, once per upload: "TEXT" / "PALT"
//   pictures/      every 15th frame: the scene before and after the effects, and each effect's
//                  own buffer, shrunk to at most 640 wide, as BMP
// tools/scene-replay/replay.py reads it.

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace dq8::gfx::record
{

// RG_RECORD set at the start: the only way any of this runs.
bool allowed();

// Presses of Home, End or the keypad's 7 that start or stop a recording, from the window's thread.
inline std::atomic<uint32_t> g_toggles{0u};
// Every press of Home or End, recording allowed or not: the overlay says so when it is not.
inline std::atomic<uint32_t> g_presses{0u};
// Recordings that could not start (their folder could not be made).
inline std::atomic<uint32_t> g_failures{0u};
// A recording runs (for the overlay's notice).
inline std::atomic<bool> g_on{false};
// Recordings finished since the start.
inline std::atomic<uint32_t> g_finished{0u};

enum class Stream
{
    Frames,
    Finish,
    Geometry,
    Textures,
};

// The render thread, at the start of each native frame: starts and stops. Whether this frame is
// recorded.
bool step();
// This frame is recorded (render thread).
bool on();
// Its number in the recording, from 0.
uint32_t frame();
// The effects' own pictures are taken this frame.
bool pictureFrame();
// One line of JSON, or bytes, at the end of a stream.
void line(Stream stream, const std::string &text);
void write(Stream stream, const void *data, size_t bytes);
// The first time this recording meets this hash (of a piece of geometry, a texture's upload).
bool first(uint64_t hash);
// RGBA pixels saved as pictures/<name>.bmp, shrunk, off the render thread.
void picture(const std::string &name, std::vector<uint8_t> rgba, uint32_t width, uint32_t height);
// The folder of the recording running, or the last one.
std::string folder();

} // namespace dq8::gfx::record
