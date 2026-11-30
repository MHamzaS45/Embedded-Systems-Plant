
#pragma once
#include <cstdint>

#include "plant_types.hpp"

namespace actuators {

void init();

void set_grow_light(int duty_percent);

// Update LED brightness and check critical sensor conditions.
// Call once after evaluating a new sensor sample.
void update_status(const plant::Sample &sample,
                   bool wifi_up,
                   bool mqtt_up,
                   std::uint32_t now_ms);
void test_leds();
// Non-blocking output timer. Call every main-loop iteration.
void tick(std::uint32_t now_ms);

} // namespace actuators
