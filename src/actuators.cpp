#include "actuators.hpp"

#include <algorithm>
#include <cstdint>

#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "pico/stdlib.h"
#include "plant_config.hpp"
#include "ws2812.pio.h"

namespace {

// ---- PWM configuration (1 MHz tick) -----------------------------------------

constexpr std::uint16_t buzzer_wrap = 499; // 2 kHz tone

void pwm_pin_init(unsigned pin, std::uint16_t wrap) {
    gpio_set_function(pin, GPIO_FUNC_PWM);
    const unsigned slice = pwm_gpio_to_slice_num(pin);
    pwm_set_clkdiv(slice, 125.0f);
    pwm_set_wrap(slice, wrap);
    pwm_set_gpio_level(pin, 0);
    pwm_set_enabled(slice, true);
}

int clamp_percent(int value) { return std::clamp(value, 0, 100); }

// ---- Buzzer alarm -----------------------------------------------------------
bool alarm_active = false;
bool critical_latched = false;  // alarm fires once per critical episode
std::uint32_t alarm_end_ms = 0;

void start_alarm(std::uint32_t now_ms) {
    alarm_active = true;
    alarm_end_ms = now_ms + plant::critical_alarm_duration_ms;
    pwm_set_gpio_level(plant::pin::buzzer, (buzzer_wrap + 1) / 2);
}

void stop_alarm() {
    pwm_set_gpio_level(plant::pin::buzzer, 0);
    alarm_active = false;
}

// ---- WS2812 RGB LEDs ----------------------------------------------------------
PIO led_pio = pio0;  // pio1 belongs to the CYW43 Wi-Fi driver
int led_sm = -1;
int grow_light_sm = -1;
int grow_light_brightness = -1;

struct Rgb { std::uint8_t r, g, b; };

constexpr Rgb green{0, 255, 0};
constexpr Rgb yellow{255, 180, 0};
constexpr Rgb blue{0, 100, 255};
constexpr Rgb amber{255, 100, 0};
constexpr Rgb red{255, 0, 0};
constexpr Rgb cyan{0, 255, 255};
constexpr Rgb off{0, 0, 0};

// Colour + brightness (0..100 %) -> WS2812 GRB word.
std::uint32_t pack(Rgb colour, int brightness) {
    brightness = clamp_percent(brightness) * plant::status_led_max_brightness / 100;
    const std::uint32_t r = colour.r * brightness / 255;
    const std::uint32_t g = colour.g * brightness / 255;
    const std::uint32_t b = colour.b * brightness / 255;
    return (g << 24) | (r << 16) | (b << 8);
}

std::uint32_t pack_white(int brightness) {
    const std::uint32_t level =
        static_cast<std::uint32_t>(clamp_percent(brightness) * 255 / 100);
    return (level << 24) | (level << 16) | (level << 8);
}

void push(const Rgb (&colours)[plant::status_led_count],
          const int (&brightness)[plant::status_led_count]) {
    if (led_sm < 0) return;
    for (unsigned i = 0; i < plant::status_led_count; ++i) {
        pio_sm_put_blocking(led_pio, led_sm, pack(colours[i], brightness[i]));
    }
    sleep_us(500);  // let the four LED frames finish / latch
}

void push_grow_light(int brightness) {
    if (grow_light_sm < 0) return;
    const std::uint32_t pixel = pack_white(brightness);
    for (unsigned i = 0; i < plant::grow_light_pixel_count; ++i) {
        pio_sm_put_blocking(led_pio, grow_light_sm, pixel);
    }
    sleep_us(350);  // WS2813 reset/latch interval
}

// ---- "How good is this reading?" scores (0..100) -------------------------------
// 100 inside the ideal band, falling linearly to 0 at the outer limits.
int range_score(int value, int zero_low, int ideal_low, int ideal_high, int zero_high) {
    if (value <= zero_low || value >= zero_high) return 0;
    if (value < ideal_low) return (value - zero_low) * 100 / (ideal_low - zero_low);
    if (value > ideal_high) return (zero_high - value) * 100 / (zero_high - ideal_high);
    return 100;
}

int soil_score(int moisture_percent) { return range_score(moisture_percent, 0, 40, 70, 100); }
int light_score(int light_percent) { return range_score(light_percent, 0, 30, 85, 100); }
int temperature_score(int tenths_c) { return range_score(tenths_c, 50, 180, 280, 400); }

// Healthy sensors never go fully dark (configurable floor).
int led_level(int score) { return std::max(score, plant::status_led_min_score); }

constexpr int fault_brightness = 50;
constexpr int wifi_brightness = 85;

// Physical strip order from DIN: temperature, soil, light, Wi-Fi.
Rgb current_colours[plant::status_led_count] = {blue, green, yellow, cyan};
int current_brightness[plant::status_led_count] = {
    100, 100, 100, 100};

}  // namespace

namespace actuators {

void init() {
    pwm_pin_init(plant::pin::buzzer, buzzer_wrap);

    led_sm = pio_claim_unused_sm(led_pio, true);
    const unsigned offset = pio_add_program(led_pio, &ws2812_program);
    ws2812_program_init(led_pio, led_sm, offset, plant::pin::status_leds, 800000.0f, false);
    grow_light_sm = pio_claim_unused_sm(led_pio, true);
    ws2812_program_init(led_pio, grow_light_sm, offset, plant::pin::grow_light_data,
                        800000.0f, false);
    sleep_us(80);

    push(current_colours, current_brightness);
    push_grow_light(0);
    grow_light_brightness = 0;
}

void set_grow_light(int brightness_percent) {
    brightness_percent = clamp_percent(brightness_percent);
    if (brightness_percent == grow_light_brightness) return;
    push_grow_light(brightness_percent);
    grow_light_brightness = brightness_percent;
}

void test_leds() {
    const Rgb test[plant::status_led_count] = {blue, green, yellow, amber};
    const int brightness[plant::status_led_count] = {100, 100, 100, 100};
    push(test, brightness);
}

void clear_leds() {
    const Rgb none[plant::status_led_count] = {off, off, off, off};
    const int zero[plant::status_led_count] = {0, 0, 0, 0};
    push(none, zero);
}

void update_status(const plant::Sample &s, bool wifi_up, std::uint32_t now_ms) {
    // LED 0 (blue): temperature from the DHT sensors.
    const bool temperature_ok =
        s.board_dht_ok && (!plant::external_dht22_enabled || s.dht_ok);
    if (temperature_ok) {
        int score = temperature_score(s.board_temperature_tenths_c);
        if (plant::external_dht22_enabled) {
            score = (score + temperature_score(s.temperature_tenths_c)) / 2;
        }
        current_colours[0] = blue;
        current_brightness[0] = led_level(score);
    } else {
        current_colours[0] = red;
        current_brightness[0] = fault_brightness;
    }

    // LED 1 (green): soil moisture from the capacitive sensor.
    if (s.soil_ok) {
        current_colours[1] = green;
        current_brightness[1] = led_level(soil_score(s.soil_percent));
    } else {
        current_colours[1] = red;
        current_brightness[1] = fault_brightness;
    }

    // LED 2 (yellow): sunlight from the Si1151.
    if (s.light_ok) {
        current_colours[2] = yellow;
        current_brightness[2] = led_level(light_score(s.light_percent));
    } else {
        current_colours[2] = red;
        current_brightness[2] = fault_brightness;
    }

    // LED 3 (cyan): Wi-Fi only; ThingSpeak/MQTT state does not affect this LED.
    current_colours[3] = wifi_up ? cyan : red;
    current_brightness[3] = wifi_up ? wifi_brightness : fault_brightness;

    push(current_colours, current_brightness);

    // ---- Critical condition detection (one alarm per episode) ----
    const bool critical =
        s.soil_percent <= plant::critical_soil_percent ||
        (s.light_ok && s.light_percent <= plant::critical_light_percent) ||
        (s.dht_ok && s.temperature_tenths_c <= plant::critical_temp_tenths_c) ||
        (s.dht_ok && s.humidity_tenths <= plant::critical_humidity_tenths);

    if (!critical) {
        critical_latched = false;
    } else if (!critical_latched) {
        critical_latched = true;
        if (!alarm_active) start_alarm(now_ms);
    }
}

void tick(std::uint32_t now_ms) {
    if (!alarm_active) return;
    if (static_cast<std::int32_t>(now_ms - alarm_end_ms) >= 0) stop_alarm();
}

}  // namespace actuators