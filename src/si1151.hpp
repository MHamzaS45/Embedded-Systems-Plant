#pragma once
#include <cstdint>
#include <optional>

// Seeed Grove Sunlight Sensor (Silicon Labs Si1151), I2C address 0x53.
namespace si1151 {
// Initialise I2C0 on the pins from plant_config.hpp, verify PART_ID (0x51),
// reset the chip and apply Seeed's two-channel configuration.
bool begin();
// Force one measurement and return the visible-light channel in raw counts.
std::optional<std::uint16_t> read_visible();
}  // namespace si1151
