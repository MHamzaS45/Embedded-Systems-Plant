#pragma once
#include <cstdint>

#include "plant_types.hpp"

// Wi-Fi (CYW43), direct sensor HTTP API, and optional MQTT publish to ThingSpeak.
// Call poll() every loop iteration; connections are handled with retry/back-off.
namespace telemetry {
bool init();                       // false if the Wi-Fi chip fails to start
void poll(std::uint32_t now_ms);   // drives Wi-Fi, DNS and the MQTT state machine
bool wifi_up();
bool mqtt_up();
void update_readings(const plant::Sample &sample, std::uint32_t sampled_at_ms);
// Queue one ThingSpeak update. Returns false if not connected (caller retries).
bool publish(const plant::Sample &sample);
}  // namespace telemetry
