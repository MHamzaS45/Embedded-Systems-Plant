#pragma once
#include <cstdint>

namespace plant {
// One complete measurement + derived state, shared by control, UI and telemetry.
struct Sample {
    // External DHT22 (outdoor air, GP22)
    bool dht_ok = false;
    std::int16_t temperature_tenths_c = 0;
    std::uint16_t humidity_tenths = 0;

    // On-board DHT11 of the Joy-IT Explorer Board (GP0)
    bool board_dht_ok = false;
    std::int16_t board_temperature_tenths_c = 0;
    std::uint16_t board_humidity_tenths = 0;

    // Capacitive soil moisture (ADC0)
    bool soil_ok = false;
    std::uint16_t soil_raw = 0;
    int soil_percent = 0;

    // Si1151 sunlight
    bool light_ok = false;
    std::uint16_t light_raw = 0;
    int light_percent = 0;

    int grow_duty_percent = 0;
    std::uint8_t alert_mask = 0;
};
}  // namespace plant