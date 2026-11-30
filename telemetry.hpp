#pragma once
#include <cstdint>

#include "plant_types.hpp"

// Wi-Fi (CYW43) + MQTT publish to ThingSpeak. Fully non-blocking: call poll()
// every loop iteration; connection loss is handled with retry/back-off.
namespace telemetry {
bool init();                       // false if the Wi-Fi chip fails to start
void poll(std::uint32_t now_ms);   // drives Wi-Fi, DNS and the MQTT state machine
bool wifi_up();
bool mqtt_up();
// Queue one ThingSpeak update. Returns false if not connected (caller retries).
bool publish(const plant::Sample &sample);
}  // namespace telemetry
