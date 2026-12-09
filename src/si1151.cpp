#include "si1151.hpp"

#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"
#include "plant_config.hpp"

namespace {
constexpr std::uint8_t address = 0x53;
constexpr std::uint32_t i2c_timeout_us = 5000;  // never hang if the sensor is unplugged

bool write_register(std::uint8_t reg, std::uint8_t value) {
    const std::uint8_t data[]{reg, value};
    return i2c_write_timeout_us(i2c0, address, data, 2, false, i2c_timeout_us) == 2;
}

std::optional<std::uint8_t> read_register(std::uint8_t reg) {
    std::uint8_t value = 0;
    if (i2c_write_timeout_us(i2c0, address, &reg, 1, true, i2c_timeout_us) != 1) {
        return std::nullopt;
    }
    if (i2c_read_timeout_us(i2c0, address, &value, 1, false, i2c_timeout_us) != 1) {
        return std::nullopt;
    }
    return value;
}

// RESPONSE0 (0x11): bit 4 = command error, low nibble = command counter.
bool wait_for_counter(std::uint8_t previous) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto response = read_register(0x11);
        if (!response || (*response & 0x10)) return false;
        if ((*response & 0x0f) == ((previous + 1) & 0x0f)) return true;
        sleep_ms(1);
    }
    return false;
}

bool send_command(std::uint8_t command) {
    const auto previous = read_register(0x11);
    return previous && write_register(0x0b, command) && wait_for_counter(*previous);
}

bool set_parameter(std::uint8_t parameter, std::uint8_t value) {
    return write_register(0x0a, value) &&
           send_command(static_cast<std::uint8_t>(parameter | 0x80));
}

bool wait_for_reset() {
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto response = read_register(0x11);
        if (response && *response == 0x2f) return true;
        sleep_ms(1);
    }
    return false;
}
}  // namespace

namespace si1151 {
bool begin() {
    i2c_init(i2c0, 100000);
    gpio_set_function(plant::pin::i2c_sda, GPIO_FUNC_I2C);
    gpio_set_function(plant::pin::i2c_scl, GPIO_FUNC_I2C);
    gpio_pull_up(plant::pin::i2c_sda);
    gpio_pull_up(plant::pin::i2c_scl);

    // Reject a missing device or a different part at this address.
    const auto part_id = read_register(0x00);
    if (!part_id || *part_id != 0x51) return false;
    if (!write_register(0x0b, 0x01) || !wait_for_reset()) return false;

    // Seeed's manual two-channel SI1151 configuration.
    return set_parameter(0x01, 0x03) && set_parameter(0x02, 0x00) &&
           set_parameter(0x03, 0x80) && set_parameter(0x04, 0x00) &&
           set_parameter(0x05, 0x00) && set_parameter(0x06, 0x0b) &&
           set_parameter(0x07, 0x80) && set_parameter(0x08, 0x00) &&
           set_parameter(0x09, 0x00);
}

std::optional<std::uint16_t> read_visible() {
    // Force one measurement before reading the visible channel bytes.
    if (!send_command(0x11)) return std::nullopt;
    const auto high = read_register(0x15);
    const auto low = read_register(0x16);
    if (!high || !low) return std::nullopt;
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(*high) << 8) | *low);
}
}  // namespace si1151
