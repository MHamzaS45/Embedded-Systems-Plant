#pragma once
#include <cstdint>

#include "plant_types.hpp"

// Pure logic (no hardware access) so it can be unit-tested on a PC.
namespace plant::control {

struct State {
    bool soil_dry = false;
    bool soil_wet = false;
    bool light_low = false;
    bool light_bright = false;
    bool temp_low = false;
    bool grow_on = false;
    bool grow_initialised = false;
    std::uint32_t grow_changed_ms = 0;
};

// Maps raw counts to 0..100 % with a two-point calibration (works for
// inverted ranges too) and clamps the result.
int raw_to_percent(std::uint16_t raw, std::uint16_t raw_at_zero,
                   std::uint16_t raw_at_hundred);

// Applies hysteresis, the grow-light minimum on/off time and fail-safes.
// Fills sample.alert_mask and sample.grow_duty_percent.
void evaluate(State &state, Sample &sample, std::uint32_t now_ms);

const char *soil_status(int percent);
const char *light_status(int percent);

}  // namespace plant::control
