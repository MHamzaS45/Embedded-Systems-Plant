#pragma once
#include <cstdint>
#include <optional>

#include "dht_decode.hpp"

// Bit-banged single-wire driver for the external DHT22 (GP22) and the Explorer
// Board's on-board DHT11 (GP0). Interrupts are masked for the ~5 ms frame.
namespace dht {
enum class Failure { none, timeout, invalid_frame };

struct ReadResult {
    std::optional<Reading> reading;
    Failure failure = Failure::none;
};

void init(unsigned pin);
// Blocking read with one retry after the sensor's minimum period
// (DHT22 2 s, DHT11 1 s). Worst case ~2.2 s / ~1.2 s.
ReadResult read(unsigned pin, Type type);
const char *failure_name(Failure failure);
}  // namespace dht
