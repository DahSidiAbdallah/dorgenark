#pragma once

// A fake PS2 main memory (32 MB, all zero) for the features' logic to read and write, as
// the game's own memory would be, with words put and read at guest addresses.

#include <cstdint>
#include <cstring>
#include <vector>

struct FakeRam
{
    std::vector<uint8_t> bytes = std::vector<uint8_t>(32u * 1024u * 1024u, 0u);

    uint8_t *data()
    {
        return bytes.data();
    }

    template <typename T>
    void put(uint32_t address, T value)
    {
        std::memcpy(bytes.data() + address, &value, sizeof(value));
    }

    template <typename T>
    T get(uint32_t address) const
    {
        T value{};
        std::memcpy(&value, bytes.data() + address, sizeof(value));
        return value;
    }
};
