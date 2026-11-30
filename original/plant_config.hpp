#pragma once

#include <cstdint>

namespace plant {
struct Calibration {
    std::uint16_t soil_dry_raw;
    std::uint16_t soil_wet_raw;
    std::uint16_t light_dark_raw;
    std::uint16_t light_bright_raw;
};

struct Thresholds {
    int soil_dry_percent;
    int soil_wet_percent;
    int light_low_percent;
    int light_bright_percent;
};

// Replace these full-range defaults after physical calibration.
inline constexpr Calibration calibration{
    920, 1000, 100, 1000};
};