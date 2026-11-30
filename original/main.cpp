
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"
#include "plant_config.hpp"

// Pimoroni Pico Explorer Drivers (Clean, folder-free includes)
#include "pico_explorer.hpp"
#include "pico_graphics.hpp"
#include "st7789.hpp"

using namespace pimoroni;

constexpr uint dht_pin = 15;
constexpr uint soil_adc_gpio = 26;
constexpr uint soil_adc_input = 0;
constexpr uint simulation_light_adc_gpio = 27;
constexpr uint simulation_light_adc_input = 1;
constexpr uint max_dht_timings = 85;
constexpr uint adc_sample_count = 16;

struct Dht22Reading {
    std::int16_t temperature_tenths_c;
    std::uint16_t humidity_tenths_percent;
};

// 8x8 Plant Sprite Grid for Pico Explorer Display
const int plant_sprite[8][8] = {
    {0, 0, 0, 1, 1, 0, 0, 0},  // Top of leaf (Green)
    {0, 0, 1, 1, 1, 1, 0, 0},  // Sprouting leaves
    {0, 0, 0, 1, 1, 0, 0, 0},  // Stem
    {0, 0, 0, 1, 1, 0, 0, 0},  // Stem
    {0, 2, 2, 2, 2, 2, 2, 0},  // Brown pot rim
    {0, 0, 2, 2, 2, 2, 0, 0},  // Brown pot body
    {0, 0, 2, 2, 2, 2, 0, 0},  // Brown pot bottom
    {0, 0, 0, 0, 0, 0, 0, 0}   // Ground space
};

// Helper function to draw our plant sprite centered on screen
void draw_plant_icon(PicoGraphics_PenRGB332 &graphics) {
    const int scale = 16; // Scales our 8x8 grid up to a sharp 128x128 image
    const int start_x = 56; // Horizontal center on 240x240 screen
    const int start_y = 56; // Vertical center on 240x240 screen

    int pen_green = graphics.create_pen(46, 204, 113);
    int pen_brown = graphics.create_pen(160, 82, 45);

    for (int row = 0; row < 8; ++row) {
        for (int col = 0; col < 8; ++col) {
            int cell_type = plant_sprite[row][col];
            if (cell_type == 0) continue;

            if (cell_type == 1) {
                graphics.set_pen(pen_green);
            } else if (cell_type == 2) {
                graphics.set_pen(pen_brown);
            }

            int block_x = start_x + (col * scale);
            int block_y = start_y + (row * scale);
            Rect block_to_draw(block_x, block_y, scale, scale);
            graphics.rectangle(block_to_draw);
        }
    }
}

// Microsecond-level pulse timer for DHT22
std::optional<uint> measure_level(bool level) {
    uint duration_us = 0;
    while (gpio_get(dht_pin) == level) {
        sleep_us(1);
        if (++duration_us == 255) {
            return std::nullopt;
        }
    }
    return duration_us;
}

// Decodes raw 40-bit DHT22 output frame
std::optional<std::array<std::uint8_t, 5>> capture_dht_payload() {
    std::array<std::uint8_t, 5> data{};
    bool last_level = true;
    uint bit_count = 0;

    gpio_set_dir(dht_pin, GPIO_OUT);
    gpio_put(dht_pin, false);
    sleep_ms(20);
    gpio_set_dir(dht_pin, GPIO_IN);

    for (uint timing = 0; timing < max_dht_timings; ++timing) {
        const auto pulse = measure_level(last_level);
        last_level = gpio_get(dht_pin);
        if (!pulse) return std::nullopt;

        if (timing >= 4 && timing % 2 == 0 && bit_count < 40) {
            auto &byte = data[bit_count / 8];
            byte <<= 1;
            if (*pulse > 16) byte |= 1;
            ++bit_count;
        }
    }

    if (bit_count != 40) return std::nullopt;
    return data;
}

// Parses sensor payloads and performs checksum validations
std::optional<Dht22Reading> read_dht22() {
    const auto data = capture_dht_payload();
    if (!data) return std::nullopt;

    const auto checksum = static_cast<std::uint8_t>(
        (*data)[0] + (*data)[1] + (*data)[2] + (*data)[3]);
    if (checksum != (*data)[4]) return std::nullopt;

    const auto humidity = static_cast<std::uint16_t>(
        ((*data)[0] << 8) | (*data)[1]);
    const auto magnitude = static_cast<std::uint16_t>(
        (((*data)[2] & 0x7f) << 8) | (*data)[3]);
    
    // Explicit type to resolve template narrowing issues with std::clamp
    const std::int16_t temperature = ((*data)[2] & 0x80)
        ? -static_cast<std::int16_t>(magnitude)
        : static_cast<std::int16_t>(magnitude);

    return Dht22Reading{temperature, humidity};
}

// Samples and averages ADC pins to smooth signal readings
std::uint16_t read_adc_average(uint input) {
    std::uint32_t total = 0;
    adc_select_input(input);
    for (uint sample = 0; sample < adc_sample_count; ++sample) {
        total += adc_read();
    }
    return static_cast<std::uint16_t>(total / adc_sample_count);
}

// Fixed-point printer to avoid floating-point overhead
void print_tenths(std::int16_t value_tenths) {
    int value = value_tenths;
    if (value < 0) {
        std::putchar('-');
        value = -value;
    }
    std::printf("%d.%d", value / 10, value % 10);
}

// Maps arbitrary hardware ranges into clean, type-safe 0-100% bounds
int raw_to_percent(
    std::uint16_t raw,
    std::uint16_t raw_at_zero,
    std::uint16_t raw_at_hundred) {
    if (raw_at_zero == raw_at_hundred) return 0;

    const auto numerator =
        (static_cast<std::int32_t>(raw) - raw_at_zero) * 100;
    const auto denominator =
        static_cast<std::int32_t>(raw_at_hundred) - raw_at_zero;
    const auto percentage = static_cast<int>(numerator / denominator);

    return std::clamp(percentage, 0, 100);
}

// Translates percentages into qualitative strings using thresholds
const char *soil_status(int percentage) {
    if (percentage < plant::thresholds.soil_dry_percent) return "DRY";
    if (percentage > plant::thresholds.soil_wet_percent) return "WET";
    return "OK";
}

const char *light_status(int percentage) {
    if (percentage < plant::thresholds.light_low_percent) return "LOW";
    if (percentage > plant::thresholds.light_bright_percent) return "BRIGHT";
    return "OK";
}

// Formats measurements for the serial dashboard output
void print_plant_status(std::uint16_t soil_raw, std::uint16_t light_raw) {
    const auto soil = raw_to_percent(
        soil_raw,
        plant::calibration.soil_dry_raw,
        plant::calibration.soil_wet_raw);
    const auto light = raw_to_percent(
        light_raw,
        plant::calibration.light_dark_raw,
        plant::calibration.light_bright_raw);

    std::printf(" | Soil: %u raw, %d%% %s",
        static_cast<unsigned>(soil_raw), soil, soil_status(soil));
    std::printf(" | Light: %u raw, %d%% %s\n",
        static_cast<unsigned>(light_raw), light, light_status(light));
}

int main() {
    stdio_init_all();

    // 1. Initialize Pico Explorer's ST7789 display
    ST7789 st7789(PicoExplorer::WIDTH, PicoExplorer::HEIGHT, ROTATE_0, false, get_spi_pins(BG_SPI_FRONT));
    PicoGraphics_PenRGB332 graphics(st7789.width, st7789.height, nullptr);

    // 2. Clear screen to black
    st7789.set_backlight(255);
    graphics.set_pen(graphics.create_pen(0, 0, 0));
    graphics.clear();

    // 3. Draw our centered pixel art plant icon
    draw_plant_icon(graphics);

    // 4. Update the display hardware
    st7789.update(&graphics);

    // 5. Leave the splash screen up on boot for 3 seconds
    sleep_ms(3000);

    // 6. Clear screen so display can be repurposed later if needed
    graphics.clear();
    st7789.update(&graphics);

    // 7. Initialize standard sensor input hardware channels
    gpio_init(dht_pin);
    adc_init();
    adc_gpio_init(soil_adc_gpio);
    adc_gpio_init(simulation_light_adc_gpio);
    sleep_ms(2500);

    while (true) {
        const auto dht = read_dht22();
        const auto soil = read_adc_average(soil_adc_input);
        const auto light = read_adc_average(simulation_light_adc_input);

        if (dht) {
            std::printf("Temperature: ");
            print_tenths(dht->temperature_tenths_c);
            std::printf(" C | Humidity: %u.%u %%",
                static_cast<unsigned>(dht->humidity_tenths_percent / 10),
                static_cast<unsigned>(dht->humidity_tenths_percent % 10));
        } else {
            std::printf("DHT22 read failed");
        }

        print_plant_status(soil, light);
        sleep_ms(plant::sample_interval_ms);
    }
}
