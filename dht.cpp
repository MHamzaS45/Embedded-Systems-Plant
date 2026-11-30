#include "dht.hpp"

#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

namespace {
// Microsecond pulse-width measurement (returns nullopt on timeout).
std::optional<unsigned> measure_level(unsigned pin, bool level) {
    const std::uint32_t start_us = time_us_32();
    while (gpio_get(pin) == level) {
        if (time_us_32() - start_us >= 255) return std::nullopt;
    }
    return time_us_32() - start_us;
}

bool wait_for_level(unsigned pin, bool level) {
    const std::uint32_t start_us = time_us_32();
    while (gpio_get(pin) != level) {
        if (time_us_32() - start_us >= 255) return false;
    }
    return true;
}

bool capture(unsigned pin, std::uint8_t (&data)[5]) {
    for (auto &b : data) b = 0;

    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, false);
    sleep_ms(20);  // start signal: >= 18 ms for DHT11, >= 1 ms for DHT22

    // Timing critical, and the CYW43 Wi-Fi chip raises interrupts:
    // mask them only for the frame itself.
    const std::uint32_t irq_state = save_and_disable_interrupts();
    gpio_set_dir(pin, GPIO_IN);

    bool ok = wait_for_level(pin, false);
    if (ok) ok = measure_level(pin, false).has_value();  // response low
    if (ok) ok = measure_level(pin, true).has_value();   // response high

    for (unsigned bit_count = 0; ok && bit_count < 40; ++bit_count) {
        if (!measure_level(pin, false)) { ok = false; break; }  // bit low
        const auto high_pulse = measure_level(pin, true);       // bit high
        if (!high_pulse) { ok = false; break; }
        auto &byte = data[bit_count / 8];
        byte = static_cast<std::uint8_t>(byte << 1);
        if (*high_pulse > 40) byte |= 1;
    }
    restore_interrupts(irq_state);
    return ok;
}
}  // namespace

namespace dht {
void init(unsigned pin) {
    gpio_init(pin);
    gpio_pull_up(pin);  // weak help; the DHT22 still wants an external 4.7-10 k pull-up
    gpio_set_dir(pin, GPIO_IN);
}

std::optional<Reading> read(unsigned pin, Type type) {
    const unsigned retry_delay_ms = (type == Type::dht22) ? 2100 : 1100;
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::uint8_t data[5];
        if (capture(pin, data)) {
            if (const auto reading = decode(data, type)) return reading;
        }
        if (attempt == 0) sleep_ms(retry_delay_ms);
    }
    return std::nullopt;
}
}  // namespace dht