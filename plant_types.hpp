#pragma once
#include <cstdint>

namespace plant {
// One complete measurement + derived state, shared by control, UI and telemetry.
struct Sample {
    bool dht_ok = false;
    std::int16_t temperature_tenths_c = 0;
    std::uint16_t humidity_tenths = 0;
    std::uint16_t soil_raw = 0;
    int soil_percent = 0;
    bool light_ok = false;
    std::uint16_t light_raw = 0;
    int light_percent = 0;
    int grow_duty_percent = 0;
    std::uint8_t alert_mask = 0;
};
}  // namespace plant
