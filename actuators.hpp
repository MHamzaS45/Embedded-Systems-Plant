#pragma once
#include <cstdint>

#include "plant_types.hpp"

// Grow light (PWM -> N-MOSFET), buzzer alarm (PWM tone) and the 4 on-board RGB LEDs.
//   LED0 green  = soil moisture   (capacitive sensor)  brighter = healthier
//   LED1 yellow = sunlight        (Si1151)             brighter = healthier
//   LED2 blue   = air temperature + humidity (DHT22)   brighter = healthier
//   LED3        = network: green = cloud ok, amber = Wi-Fi only, red = offline
// A failed sensor shows its LED dim RED instead.
namespace actuators {

void init();

// 0..100 %. Output is OFF at boot until the first call.
void set_grow_light(int duty_percent);

// Update LED brightness and check critical sensor conditions.
// Call once after evaluating a new sensor sample.
void update_status(const plant::Sample &sample, bool wifi_up, bool mqtt_up,
                   std::uint32_t now_ms);

// All four LEDs at full test colours (red, green, blue, white).
void test_leds();

// Turn all LEDs off (e.g. after the start-up test).
void clear_leds();

// Non-blocking output timer (ends the buzzer alarm). Call every main-loop iteration.
void tick(std::uint32_t now_ms);

}  // namespace actuators