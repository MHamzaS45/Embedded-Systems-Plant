#pragma once
#include <cstdint>
#include <optional>

namespace dht22 {
struct Reading {
    std::int16_t temperature_tenths_c;
    std::uint16_t humidity_tenths_percent;
};

void init(unsigned pin);
// Blocking ~5 ms bit-bang read. Sensor needs >= 2 s between reads.
std::optional<Reading> read(unsigned pin);
}  // namespace dht22
