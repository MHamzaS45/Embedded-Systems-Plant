#include <cassert>
#include <cstdint>

#include "dht_decode.hpp"

int main() {
    const std::uint8_t valid_dht22_frame[5] = {0x00, 0x9d, 0x00, 0x6b, 0x08};
    const auto reading = dht::decode(valid_dht22_frame, dht::Type::dht22);
    assert(reading);
    assert(reading->temperature_tenths_c == 107);
    assert(reading->humidity_tenths_percent == 157);

    const std::uint8_t corrupted_frame[5] = {0x80, 0x9d, 0x80, 0x6b, 0x09};
    assert(!dht::decode(corrupted_frame, dht::Type::dht22));
}
