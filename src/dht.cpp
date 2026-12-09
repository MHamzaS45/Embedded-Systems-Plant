#include "dht.hpp"
#include <cstdio>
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

    unsigned first_low_us = 0;
    unsigned first_high_us = 0;
    unsigned bits_read = 0;
    bool skipped_response_pulse = false;

    // Normally the response pulse above leaves the line at the first data bit.
    // If the response pulse is still present, skip that unmistakable ~80/80 us pair.
    for (unsigned pulse_count = 0; ok && bits_read < 40 && pulse_count < 41;
         ++pulse_count) {
        const auto low_pulse = measure_level(pin, false);
        const auto high_pulse = low_pulse ? measure_level(pin, true) : std::nullopt;
        if (!low_pulse || !high_pulse) {
            ok = false;
            break;
        }

        if (bits_read == 0 && *low_pulse >= 70 && *high_pulse >= 70) {
            skipped_response_pulse = true;
            continue;
        }

        if (bits_read == 0) {
            first_low_us = *low_pulse;
            first_high_us = *high_pulse;
        }

        auto &byte = data[bits_read / 8];
        byte = static_cast<std::uint8_t>(byte << 1);
        if (*high_pulse > 50) byte |= 1;
        ++bits_read;
    }

    ok = ok && bits_read == 40;
    restore_interrupts(irq_state);

    if (ok) {
        printf("[DHT TIMING] First bit LOW: %u us | HIGH: %u us%s\n",
               first_low_us, first_high_us,
               skipped_response_pulse ? " | skipped response pulse" : "");
    }
    return ok;
}
}  // namespace

namespace dht {
void init(unsigned pin) {
    gpio_init(pin);
    gpio_pull_up(pin);  // weak help; the DHT22 still wants an external 4.7-10 k pull-up
    gpio_set_dir(pin, GPIO_IN);
}

dht::ReadResult read(unsigned pin, Type type) {
    const unsigned retry_delay_ms = (type == Type::dht22) ? 2100 : 1100;
    ReadResult result;
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::uint8_t data[5];
        
if (capture(pin, data)) {
    if (const auto reading = decode(data, type)) {
        result.reading = reading;
        result.failure = Failure::none;
        return result;
    }

    const auto expected_checksum = static_cast<std::uint8_t>(
        data[0] + data[1] + data[2] + data[3]
    );

    const auto humidity = static_cast<unsigned>(
        (data[0] << 8) | data[1]
    );

    std::printf(
        "[DHT DEBUG] RAW: %02X %02X %02X %02X %02X\n",
        data[0], data[1], data[2], data[3], data[4]
    );

    std::printf(
        "[DHT DEBUG] Checksum expected: %02X | Received: %02X\n",
        expected_checksum, data[4]
    );

    std::printf(
        "[DHT DEBUG] Humidity raw: %u\n", humidity
    );

    result.failure = Failure::invalid_frame;
} else {
    result.failure = Failure::timeout;
}

        if (attempt == 0) sleep_ms(retry_delay_ms);
    }
    return result;
}

const char *failure_name(Failure failure) {
    switch (failure) {
        case Failure::none: return "none";
        case Failure::timeout: return "pulse timeout";
        case Failure::invalid_frame: return "invalid frame/checksum";
    }
    return "unknown";
}
}  // namespace dht
