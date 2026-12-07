#pragma once
#include <cstdint>

#include "plant_types.hpp"

// Addressable grow-light strip, buzzer alarm (PWM tone) and the 4 on-board RGB LEDs.
//   LED0 blue   = temperature (DHT11 + enabled DHT22), brighter = healthier
//   LED1 green  = soil moisture (capacitive sensor), brighter = healthier
//   LED2 yellow = sunlight (Si1151), brighter = healthier
//   LED3 cyan   = Wi-Fi connected; red = Wi-Fi disconnected (independent of MQTT)
// Sensor faults show red.
namespace actuators {

void init();

// 0..100 % brightness. Output is OFF at boot until enabled.
void set_grow_light(int brightness_percent);

// Update LED brightness and check critical sensor conditions.
// Call once after evaluating a new sensor sample.
void update_status(const plant::Sample &sample, bool wifi_up, std::uint32_t now_ms);

// All four LEDs at full test colours (red, green, blue, white).
void test_leds();

// Turn all LEDs off (e.g. after the start-up test).
void clear_leds();

// Non-blocking output timer (ends the buzzer alarm). Call every main-loop iteration.
void tick(std::uint32_t now_ms);

}  // namespace actuators