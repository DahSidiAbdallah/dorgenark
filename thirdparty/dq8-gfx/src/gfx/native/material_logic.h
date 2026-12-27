#pragma once

// What a texture is made of (Rogue Galaxy: added): known by the hash of the game's own bytes, from
// a list looked over by eye (the game's src/texture_kinds.inc). The grass, the leaves, the water
// and the metal of the new look go by it. A texture not on the list has no kind, and is drawn as
// ever.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace dq8::gfx::native::logic
{

enum MaterialKind : uint8_t
{
    kKindNone = 0,
    kKindGrass = 1,  // ground grown over with grass
    kKindLeaves = 2, // leaves, and grass painted on a card with holes
    kKindWater = 3,
    kKindMetal = 4,
    kKindWorn = 5, // rust and weathered hulls: a faint shine
    kKindBlade = 6, // the grass we draw (grass_logic.h): on no texture, only in the surface pass's flags
    kKindPerson = 7, // people, monsters and what they carry: likewise
    kKindMossy = 8,  // stone and earth with green on it: plants grow where it is green
    kKindSand = 9,
    kKindOldWall = 10, // a wall out in the green: ivy grows on it in patches, bare stone or not
};

struct KnownKind
{
    uint64_t hash;
    uint8_t kind;
};

// The list is sorted by hash.
inline uint8_t kindOf(const KnownKind *list, size_t count, uint64_t hash)
{
    const KnownKind *const end = list + count;
    const KnownKind *const at = std::lower_bound(list, end, hash, [](const KnownKind &k, uint64_t h) { return k.hash < h; });
    return at != end && at->hash == hash ? at->kind : uint8_t(kKindNone);
}

// The surface pass's flags hold it above their own four bits (surface_logic.h).
constexpr uint32_t kKindShift = 4u;
inline uint32_t kindFlags(uint8_t kind) { return uint32_t(kind & 15u) << kKindShift; }

// How much metal of a kind mirrors, of what the game's own shiny pieces do (native_meshes.cpp
// drawShine): the pixel's own colour says the rest (scene_finish.frag).
inline float kindShine(uint8_t kind) { return kind == kKindMetal ? 0.55f : kind == kKindWorn ? 0.22f : 0.0f; }

} // namespace dq8::gfx::native::logic
