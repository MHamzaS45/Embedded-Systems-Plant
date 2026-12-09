#pragma once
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
};

// Maps raw counts to 0..100 % with a two-point calibration (works for
// inverted ranges too) and clamps the result.
int raw_to_percent(std::uint16_t raw, std::uint16_t raw_at_zero,
                   std::uint16_t raw_at_hundred);

// Applies alert hysteresis and grow-light threshold/fail-safe behavior.
// Fills sample.alert_mask and sample.grow_duty_percent (strip brightness).
void evaluate(State &state, Sample &sample);

const char *soil_status(int percent);
const char *light_status(int percent);

}  // namespace plant::control
