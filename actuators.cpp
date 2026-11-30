
#include "actuators.hpp"
#include "pico/stdlib.h"
#include <cstdint>
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "plant_config.hpp"
#include "ws2812.pio.h"

namespace {

// ---- PWM configuration -----------------------------------------------------

constexpr std::uint16_t grow_wrap = 999;
constexpr std::uint16_t buzzer_wrap = 499;

// ---- PWM helper ------------------------------------------------------------

void pwm_pin_init(unsigned pin, std::uint16_t wrap) {
    gpio_set_function(pin, GPIO_FUNC_PWM);

    const unsigned slice = pwm_gpio_to_slice_num(pin);

    pwm_set_clkdiv(slice, 125.0f);
    pwm_set_wrap(slice, wrap);
    pwm_set_gpio_level(pin, 0);
    pwm_set_enabled(slice, true);
}

// ---- Buzzer state ----------------------------------------------------------

bool alarm_active = false;
bool critical_latched = false;

std::uint32_t alarm_end_ms = 0;

void start_alarm(std::uint32_t now_ms) {
    alarm_active = true;
    alarm_end_ms = now_ms + plant::critical_alarm_duration_ms;

    pwm_set_gpio_level(
        plant::pin::buzzer,
        (buzzer_wrap + 1) / 2
    );
}

void stop_alarm() {
    pwm_set_gpio_level(plant::pin::buzzer, 0);
    alarm_active = false;
}

// ---- WS2812 RGB LEDs -------------------------------------------------------

PIO led_pio = pio0;
int led_sm = -1;

struct Rgb {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

constexpr Rgb green{0, 255, 0};
constexpr Rgb yellow{255, 180, 0};
constexpr Rgb blue{0, 100, 255};
constexpr Rgb amber{255, 100, 0};
constexpr Rgb red{255, 0, 0};
constexpr Rgb off{0, 0, 0};

int clamp_percent(int value) {
    if (value < 0) return 0;
    if (value > 100) return 100;
    return value;
}

// Convert colour and brightness into WS2812 GRB data.
std::uint32_t pack(Rgb colour, int brightness) {
    brightness = clamp_percent(brightness);

    brightness =
        brightness * plant::status_led_max_brightness / 100;

    const std::uint32_t r =
        colour.r * brightness / 255;

    const std::uint32_t g =
        colour.g * brightness / 255;

    const std::uint32_t b =
        colour.b * brightness / 255;

    return (g << 24) | (r << 16) | (b << 8);
}

void push(
    const Rgb (&colours)[plant::status_led_count],
    const int (&brightness)[plant::status_led_count]
) {
    if (led_sm < 0) return;

    for (unsigned i = 0; i < plant::status_led_count; ++i) {
        pio_sm_put_blocking(
            led_pio,
            led_sm,
            pack(colours[i], brightness[i])
        );
    }

    // Wait for the four LED transmissions to finish.
    sleep_us(500);
}

// ---- Sensor suitability calculations -------------------------------------

int range_score(
    int value,
    int zero_low,
    int ideal_low,
    int ideal_high,
    int zero_high
) {
    if (value <= zero_low || value >= zero_high) {
        return 0;
    }

    if (value < ideal_low) {
        return (value - zero_low) * 100 /
               (ideal_low - zero_low);
    }

    if (value > ideal_high) {
        return (zero_high - value) * 100 /
               (zero_high - ideal_high);
    }

    return 100;
}

int soil_score(int moisture) {
    return range_score(moisture, 0, 40, 70, 100);
}

int light_score(int sunlight) {
    return range_score(sunlight, 0, 30, 85, 100);
}

int temperature_score(int tenths_c) {
    return range_score(tenths_c, 50, 180, 280, 400);
}

int humidity_score(int tenths_percent) {
    return range_score(tenths_percent, 150, 400, 700, 950);
}

// ---- Current LED state -----------------------------------------------------

Rgb current_colours[plant::status_led_count] = {
    off, off, off, off
};

int current_brightness[plant::status_led_count] = {
    0, 0, 0, 0
};

} // namespace

namespace actuators {

// ---- Initialization --------------------------------------------------------

void init() {
    pwm_pin_init(plant::pin::grow_light, grow_wrap);
    pwm_pin_init(plant::pin::buzzer, buzzer_wrap);

    led_sm = pio_claim_unused_sm(led_pio, true);

    const unsigned offset =
        pio_add_program(led_pio, &ws2812_program);

    ws2812_program_init(
        led_pio,
        led_sm,
        offset,
        plant::pin::status_leds,
        800000.0f,
        false
    );

    const Rgb initial[plant::status_led_count] = {
        off, off, off, off
    };

    const int brightness[plant::status_led_count] = {
        0, 0, 0, 0
    };

    push(initial, brightness);
}

// ---- Grow light ------------------------------------------------------------

void set_grow_light(int duty_percent) {
    duty_percent = clamp_percent(duty_percent);

    pwm_set_gpio_level(
        plant::pin::grow_light,
        static_cast<std::uint16_t>(
            (grow_wrap + 1) * duty_percent / 100
        )
    );
}

// ---- LED test --------------------------------------------------------------

void test_leds() {
    const Rgb test[plant::status_led_count] = {
        {255, 0, 0},
        {0, 255, 0},
        {0, 0, 255},
        {255, 255, 255}
    };

    const int brightness[plant::status_led_count] = {
        100, 100, 100, 100
    };

    push(test, brightness);
}

// ---- Sensor status and LED brightness -------------------------------------

void update_status(
    const plant::Sample &s,
    bool wifi_up,
    bool mqtt_up,
    std::uint32_t now_ms
) {
    // LED 0: Soil moisture.
    current_colours[0] = green;
    current_brightness[0] = soil_score(s.soil_percent);

    // LED 1: Sunlight.
    if (s.light_ok) {
        current_colours[1] = yellow;
        current_brightness[1] = light_score(s.light_percent);
    } else {
        current_colours[1] = red;
        current_brightness[1] = 15;
    }

    // LED 2: Air temperature and humidity.
    if (s.dht_ok) {
        const int temp =
            temperature_score(s.temperature_tenths_c);

        const int humidity =
            humidity_score(s.humidity_tenths);

        current_colours[2] = blue;
        current_brightness[2] = (temp + humidity) / 2;
    } else {
        current_colours[2] = red;
        current_brightness[2] = 15;
    }

    // LED 3: Network status.
    if (wifi_up && mqtt_up) {
        current_colours[3] = green;
        current_brightness[3] = 45;
    } else if (wifi_up) {
        current_colours[3] = amber;
        current_brightness[3] = 45;
    } else {
        current_colours[3] = red;
        current_brightness[3] = 45;
    }

    push(current_colours, current_brightness);

    // ---- Critical condition detection ----

    const bool soil_critical =
        s.soil_percent <= plant::critical_soil_percent;

    const bool light_critical =
        s.light_ok &&
        s.light_percent <= plant::critical_light_percent;

    const bool temp_critical =
        s.dht_ok &&
        s.temperature_tenths_c <= plant::critical_temp_tenths_c;

    const bool humidity_critical =
        s.dht_ok &&
        s.humidity_tenths <= plant::critical_humidity_tenths;

    const bool critical =
        soil_critical ||
        light_critical ||
        temp_critical ||
        humidity_critical;

    if (!critical) {
        critical_latched = false;
    } else if (!critical_latched) {
        critical_latched = true;

        if (!alarm_active) {
            start_alarm(now_ms);
        }
    }
}

// ---- Non-blocking buzzer timer --------------------------------------------

void tick(std::uint32_t now_ms) {
    if (!alarm_active) return;

    if (static_cast<std::int32_t>(
            now_ms - alarm_end_ms) >= 0) {
        stop_alarm();
    }
}

} // namespace actuators
