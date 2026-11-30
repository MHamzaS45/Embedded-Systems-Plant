#pragma once

#include <cstdint>
#include <optional>

namespace si1151 {
// Initialize the I2C bus and verify the physical sensor.
bool begin();

// Return one 16-bit visible-light count when a read succeeds.
std::optional<std::uint16_t> read_visible();
}