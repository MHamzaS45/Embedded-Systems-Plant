#pragma once
// Pure decoding of a 5-byte DHT11/DHT22 frame (header-only so it can be unit-tested on a PC).
#include <cstdint>
#include <optional>

namespace dht {

enum class Type { dht11, dht22 };

struct Reading {
    std::int16_t temperature_tenths_c;
    std::uint16_t humidity_tenths_percent;
};

inline std::optional<Reading> decode(const std::uint8_t (&d)[5], Type type) {
    const auto checksum = static_cast<std::uint8_t>(d[0] + d[1] + d[2] + d[3]);
    if (checksum != d[4]) return std::nullopt;

    if (type == Type::dht22) {
        // 16-bit humidity in 0.1 %, 15-bit temperature magnitude in 0.1 C + sign bit.
        const auto humidity = static_cast<std::uint16_t>((d[0] << 8) | d[1]);
        const auto magnitude = static_cast<std::uint16_t>(((d[2] & 0x7f) << 8) | d[3]);
        if (humidity > 1000) return std::nullopt;
        const std::int16_t t = (d[2] & 0x80) ? -static_cast<std::int16_t>(magnitude)
                                             : static_cast<std::int16_t>(magnitude);
        return Reading{t, humidity};
    }

    // DHT11: integer byte + decimal byte (decimal is 0 on most parts; bit 7 of d[3] = sign).
    if (d[0] > 100) return std::nullopt;
    const int humidity = d[0] * 10 + (d[1] % 10);
    const int magnitude = d[2] * 10 + ((d[3] & 0x7f) % 10);
    const int t = (d[3] & 0x80) ? -magnitude : magnitude;
    return Reading{static_cast<std::int16_t>(t), static_cast<std::uint16_t>(humidity)};
}

}  // namespace dht