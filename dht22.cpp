#include "dht22.hpp"

#include <array>

#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

namespace {
constexpr unsigned max_timings = 85;

// Microsecond pulse-width measurement (returns nullopt on timeout).
std::optional<unsigned> measure_level(unsigned pin, bool level) {
    unsigned duration_us = 0;
    while (gpio_get(pin) == level) {
        sleep_us(1);
        if (++duration_us == 255) return std::nullopt;
    }
    return duration_us;
}

std::optional<std::array<std::uint8_t, 5>> capture(unsigned pin) {
    std::array<std::uint8_t, 5> data{};
    bool last_level = true;
    unsigned bit_count = 0;

    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, false);
    sleep_ms(20);  // start signal (>= 1 ms for DHT22)

    // The frame is timing critical and the CYW43 Wi-Fi chip raises
    // interrupts: mask them for the ~5 ms of the transfer only.
    const std::uint32_t irq_state = save_and_disable_interrupts();
    gpio_set_dir(pin, GPIO_IN);

    bool ok = true;
    for (unsigned timing = 0; timing < max_timings; ++timing) {
        const auto pulse = measure_level(pin, last_level);
        last_level = gpio_get(pin);
        if (!pulse) { ok = false; break; }
        if (timing >= 4 && timing % 2 == 0 && bit_count < 40) {
            auto &byte = data[bit_count / 8];
            byte = static_cast<std::uint8_t>(byte << 1);
            if (*pulse > 16) byte |= 1;
            ++bit_count;
        }
    }
    restore_interrupts(irq_state);

    if (!ok || bit_count != 40) return std::nullopt;
    return data;
}
}  // namespace

namespace dht22 {
void init(unsigned pin) {
    gpio_init(pin);
    gpio_pull_up(pin);  // weak help; still fit an external 4.7-10 k pull-up
    gpio_set_dir(pin, GPIO_IN);
}

std::optional<Reading> read(unsigned pin) {
    for (int attempt = 0; attempt < 2; ++attempt) {  // one retry on a bad frame
        const auto data = capture(pin);
        if (data) {
            const auto &d = *data;
            const auto checksum =
                static_cast<std::uint8_t>(d[0] + d[1] + d[2] + d[3]);
            if (checksum == d[4]) {
                const auto humidity = static_cast<std::uint16_t>((d[0] << 8) | d[1]);
                const auto magnitude =
                    static_cast<std::uint16_t>(((d[2] & 0x7f) << 8) | d[3]);
                const std::int16_t temperature =
                    (d[2] & 0x80) ? -static_cast<std::int16_t>(magnitude)
                                  : static_cast<std::int16_t>(magnitude);
                return Reading{temperature, humidity};
            }
        }
        if (attempt == 0) sleep_ms(2100);  // honour the 2 s minimum period before the retry
    }
    return std::nullopt;
}
}  // namespace dht22
