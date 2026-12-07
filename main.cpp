// Smart Plant Care Station - Raspberry Pi Pico W on the Joy-IT Explorer Board.
// Sensors : DHT22 (GP22), on-board DHT11 (GP0), Grove CAPACITIVE soil moisture (ADC0/GP26),
//           Grove sunlight Si1151 (I2C0 GP4/GP5)
// Outputs : grow light via N-MOSFET PWM (GP21), buzzer (GP27), 4 RGB LEDs (GP1), 1.8" TFT (SPI0)
// Cloud   : MQTT -> ThingSpeak (see telemetry.cpp, secrets.hpp)

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "actuators.hpp"
#include "bulbasaur_image.hpp"
#include "control.hpp"
#include "dht.hpp"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"
#include "plant_config.hpp"
#include "plant_types.hpp"
#include "si1151.hpp"
#include "telemetry.hpp"

// Pimoroni display stack
#include "common/pimoroni_common.hpp"
#include "drivers/st7735/st7735.hpp"
#include "libraries/pico_graphics/pico_graphics.hpp"

using namespace pimoroni;

namespace {

// -----------------------------------------------------------------------------
// Bulbasaur sprite (source image is packed RGB332, matching the display buffer)
// Nearest-neighbour scaling keeps it crisp.
// -----------------------------------------------------------------------------
void draw_bulbasaur_scaled(PicoGraphics &g, int x, int y, int width, int height) {
    for (int dy = 0; dy < height; ++dy) {
        for (int dx = 0; dx < width; ++dx) {
            const int source_x = dx * bulbasaur_image::width / width;
            const int source_y = dy * bulbasaur_image::height / height;
            const std::uint8_t pixel =
                bulbasaur_image::pixels[source_y * bulbasaur_image::width + source_x];
            g.set_pen(static_cast<int>(pixel));
            g.pixel(Point(x + dx, y + dy));
        }
    }
}

void draw_bulbasaur(PicoGraphics &g) {
    draw_bulbasaur_scaled(g, 0, 0, plant::tft_width, plant::tft_height);
}

void test_tft_colours(PicoGraphics &g, ST7735 &display) {
    g.set_pen(g.create_pen(0, 0, 0));
    g.clear();
    g.set_pen(g.create_pen(255, 0, 0));
    g.rectangle(Rect(0, 0, 80, 64));
    g.set_pen(g.create_pen(0, 255, 0));
    g.rectangle(Rect(80, 0, 80, 64));
    g.set_pen(g.create_pen(0, 0, 255));
    g.rectangle(Rect(0, 64, 80, 64));
    g.set_pen(g.create_pen(255, 255, 255));
    g.rectangle(Rect(80, 64, 80, 64));
    display.update(&g);
}

// -----------------------------------------------------------------------------
// TFT dashboard (160 x 128): simple rows, every string measured so nothing is cut off
//
//   +--------------------------------------+
//   | BULBASAUR'S                  [sprite]|  header   y   0..21
//   | MONITOR                              |
//   | SOIL                           45%   |  row      y  24..45  (+ bar)
//   | ======================--------       |
//   | LIGHT                          60%   |  row      y  48..69  (+ bar)
//   | ============================------   |
//   | AIR                      21.4C 48%   |  row      y  72..93  (DHT22)
//   | BOARD                    22.0C 40%   |  row      y  96..117 (DHT11)
//   | GROW 80%                    CLOUD OK |  footer   y 119..127
//   +--------------------------------------+
// -----------------------------------------------------------------------------
constexpr int W = plant::tft_width;
constexpr int H = plant::tft_height;
constexpr int margin = 4;
constexpr int label_zone = 46;          // px reserved for the row label
constexpr int rows_top = 24;
constexpr int row_pitch = 24;
constexpr int footer_y = 119;
constexpr int no_wrap = 10000;          // text() wraps words onto a 2nd line: never allow it

// Largest scale (<= max_scale) at which `s` fits in max_w pixels (minimum 1).
int fit_scale(PicoGraphics &g, const char *s, int max_w, int max_scale) {
    for (int scale = max_scale; scale > 1; --scale) {
        if (g.measure_text(s, scale) <= max_w) return scale;
    }
    return 1;
}

void text_left(PicoGraphics &g, const char *s, int x, int y, int max_w, int max_scale) {
    g.text(s, Point(x, y), no_wrap, fit_scale(g, s, max_w, max_scale));
}

void text_right(PicoGraphics &g, const char *s, int right, int y, int max_w, int max_scale) {
    const int scale = fit_scale(g, s, max_w, max_scale);
    g.text(s, Point(right - g.measure_text(s, scale), y), no_wrap, scale);
}

struct Pens {
    int black, white, grey, dark, green, red, amber, yellow, cyan;
};

Pens make_pens(PicoGraphics &g) {
    return {g.create_pen(0, 0, 0),       g.create_pen(255, 255, 255), g.create_pen(150, 150, 150),
            g.create_pen(50, 50, 50),    g.create_pen(46, 204, 113),  g.create_pen(231, 76, 60),
            g.create_pen(255, 170, 0),   g.create_pen(255, 220, 60),  g.create_pen(80, 200, 255)};
}

void format_air(char *out, std::size_t n, std::int16_t tenths_c, std::uint16_t tenths_rh) {
    const int t = tenths_c;
    std::snprintf(out, n, "%s%d.%dC %u%%", t < 0 ? "-" : "", std::abs(t) / 10, std::abs(t) % 10,
                  static_cast<unsigned>(tenths_rh / 10));
}

// One row: small label on the left, big value on the right, optional progress bar.
void draw_row(PicoGraphics &g, const Pens &p, int y, const char *label, const char *value,
              int value_pen, int bar_percent, int bar_pen) {
    g.set_pen(p.grey);
    text_left(g, label, margin, y + 4, label_zone - margin, 1);

    g.set_pen(value_pen);
    text_right(g, value, W - margin, y, W - 2 * margin - label_zone, 2);

    if (bar_percent >= 0) {
        constexpr int bar_w = W - 2 * margin;
        constexpr int bar_h = 3;
        g.set_pen(p.dark);
        g.rectangle(Rect(margin, y + 19, bar_w, bar_h));
        g.set_pen(bar_pen);
        g.rectangle(Rect(margin, y + 19, bar_w * std::clamp(bar_percent, 0, 100) / 100, bar_h));
    }
}

void draw_dashboard(PicoGraphics &g, const plant::Sample &s, bool wifi, bool mqtt) {
    const Pens p = make_pens(g);
    char value[24];

    g.set_pen(p.black);
    g.clear();
    g.set_font("bitmap8");

    // Header: two short lines left of a small mascot.
    g.set_pen(p.cyan);
    text_left(g, "BULBASAUR'S", margin, 3, W - margin - 28, 1);
    text_left(g, "MONITOR", margin, 13, W - margin - 28, 1);
    draw_bulbasaur_scaled(g, W - 24, 1, 20, 20);

    // Soil (capacitive sensor).
    std::snprintf(value, sizeof value, "%d%%", s.soil_percent);
    const bool soil_bad = s.alert_mask & (plant::alert_soil_dry | plant::alert_soil_wet);
    draw_row(g, p, rows_top, "SOIL", value, soil_bad ? p.red : p.green, s.soil_percent,
             soil_bad ? p.red : p.green);

    // Sunlight (Si1151).
    if (s.light_ok) {
        std::snprintf(value, sizeof value, "%d%%", s.light_percent);
        const bool low = s.alert_mask & plant::alert_light_low;
        draw_row(g, p, rows_top + row_pitch, "LUMINOSITY", value, low ? p.amber : p.yellow,
                 s.light_percent, low ? p.amber : p.yellow);
    } else {
        draw_row(g, p, rows_top + row_pitch, "LUMINOSITY", "FAIL", p.red, -1, 0);
    }

    // Outdoor air (external DHT22).
    if (!plant::external_dht22_enabled) {
        draw_row(g, p, rows_top + 2 * row_pitch, "AIR", "OFF", p.grey, -1, 0);
    } else if (s.dht_ok) {
        format_air(value, sizeof value, s.temperature_tenths_c, s.humidity_tenths);
        draw_row(g, p, rows_top + 2 * row_pitch, "PLANT TEMP", value,
                 (s.alert_mask & plant::alert_temp_low) ? p.red : p.cyan, -1, 0);
    } else {
        draw_row(g, p, rows_top + 2 * row_pitch, "PLANT TEMP", "FAIL", p.red, -1, 0);
    }

    // On-board DHT11.
    if (s.board_dht_ok) {
        format_air(value, sizeof value, s.board_temperature_tenths_c, s.board_humidity_tenths);
        draw_row(g, p, rows_top + 3 * row_pitch, "ENV TEMP", value, p.white, -1, 0);
    } else {
        draw_row(g, p, rows_top + 3 * row_pitch, "ENV TEMP", "FAIL", p.red, -1, 0);
    }

    // Footer: grow light on the left, network on the right.
    std::snprintf(value, sizeof value, "GROW %d%%", s.grow_duty_percent);
    g.set_pen(s.grow_duty_percent > 0 ? p.amber : p.grey);
    text_left(g, value, margin, footer_y, 70, 1);

    const char *net = mqtt ? "CLOUD OK" : wifi ? "WIFI OK" : "OFFLINE";
    g.set_pen(mqtt ? p.green : wifi ? p.amber : p.red);
    text_right(g, net, W - margin, footer_y, W - 2 * margin - 74, 1);
}

// -----------------------------------------------------------------------------
// Sensor helpers
// -----------------------------------------------------------------------------
std::uint16_t read_adc_average(unsigned input) {
    std::uint32_t total = 0;
    adc_select_input(input);
    for (unsigned i = 0; i < plant::adc_sample_count; ++i) total += adc_read();
    return static_cast<std::uint16_t>(total / plant::adc_sample_count);
}

void print_tenths(std::int16_t tenths) {
    int value = tenths;
    if (value < 0) { std::putchar('-'); value = -value; }
    std::printf("%d.%d", value / 10, value % 10);
}

void print_sample(const plant::Sample &s) {
    if (!plant::external_dht22_enabled) {
        std::printf("DHT22 disabled");
    } else if (s.dht_ok) {
        std::printf("DHT22: ");
        print_tenths(s.temperature_tenths_c);
        std::printf(" C %u.%u %%", static_cast<unsigned>(s.humidity_tenths / 10),
                    static_cast<unsigned>(s.humidity_tenths % 10));
    } else {
        std::printf("DHT22 read failed");
    }
    if (s.board_dht_ok) {
        std::printf(" | DHT11(board): ");
        print_tenths(s.board_temperature_tenths_c);
        std::printf(" C %u.%u %%", static_cast<unsigned>(s.board_humidity_tenths / 10),
                    static_cast<unsigned>(s.board_humidity_tenths % 10));
    } else {
        std::printf(" | DHT11(board) read failed");
    }
    std::printf(" | Soil: %u raw, %d%% %s", static_cast<unsigned>(s.soil_raw), s.soil_percent,
                plant::control::soil_status(s.soil_percent));
    if (s.light_ok) {
        std::printf(" | Light: %u raw, %d%% %s", static_cast<unsigned>(s.light_raw),
                    s.light_percent, plant::control::light_status(s.light_percent));
    } else {
        std::printf(" | Light: Si1151 read failed");
    }
    std::printf(" | Grow: %d%% | alerts: 0x%02x\n", s.grow_duty_percent,
                static_cast<unsigned>(s.alert_mask));
}

}  // namespace

// -----------------------------------------------------------------------------
// Main
// -----------------------------------------------------------------------------
int main() {
    stdio_init_all();

    // 1. Outputs in safe states; optional LED self-test.
    actuators::init();
    actuators::set_grow_light(0);
    if (plant::startup_led_test_ms) {
        actuators::test_leds();
        sleep_ms(plant::startup_led_test_ms);
    }

    // 2. Reset the TFT using GP6, then bring up the display.
    gpio_init(plant::pin::tft_res);
    gpio_set_dir(plant::pin::tft_res, GPIO_OUT);
    gpio_put(plant::pin::tft_res, false);
    sleep_ms(20);
    gpio_put(plant::pin::tft_res, true);
    sleep_ms(120);

    ST7735 st7735(plant::tft_width, plant::tft_height,
                  SPIPins{spi0, plant::pin::tft_cs, plant::pin::tft_sck, plant::pin::tft_mosi,
                          PIN_UNUSED, plant::pin::tft_dc, plant::pin::tft_bl});
    PicoGraphics_PenRGB332 graphics(st7735.width, st7735.height, nullptr);

    // 3. Splash screen.
    graphics.set_pen(graphics.create_pen(255, 255, 255));
    graphics.clear();
    draw_bulbasaur(graphics);
    st7735.update(&graphics);
    sleep_ms(3000);

    // 4. Sensors.
    if (plant::external_dht22_enabled) dht::init(plant::pin::dht22);
    dht::init(plant::pin::dht11_board);
    adc_init();
    adc_gpio_init(plant::pin::soil_adc);

    bool light_sensor_ready = si1151::begin();
    if (!light_sensor_ready) std::printf("Si1151 not found at 0x53 - check Grove wiring\n");

    if (plant::startup_tft_colour_test_ms) {
        test_tft_colours(graphics, st7735);
        sleep_ms(plant::startup_tft_colour_test_ms);
    }

    // 5. Network and watchdog.
    if (!telemetry::init()) std::printf("Wi-Fi chip init failed - running offline\n");
    watchdog_enable(plant::watchdog_timeout_ms, true);

    // 6. Application state.
    plant::control::State control_state;
    plant::Sample sample;
    bool have_sample = false;
    std::uint32_t next_sample = 0;
    std::uint32_t next_publish = 0;

    // 7. Main loop.
    while (true) {
        const std::uint32_t now = to_ms_since_boot(get_absolute_time());

        telemetry::poll(now);    // Wi-Fi / MQTT state machine
        actuators::tick(now);    // ends the buzzer alarm

        if (static_cast<std::int32_t>(now - next_sample) >= 0) {
            plant::Sample s;

            // External DHT22 (outdoor air), when one is connected.
            if (plant::external_dht22_enabled) {
                const auto result = dht::read(plant::pin::dht22, dht::Type::dht22);
                if (result.reading) {
                    s.dht_ok = true;
                    s.temperature_tenths_c = result.reading->temperature_tenths_c;
                    s.humidity_tenths = result.reading->humidity_tenths_percent;
                } else {
                    std::printf("DHT22 FAILED: %s | Reading available: %s\n", dht::failure_name(result.failure),
                    result.reading ? "YES" : "NO"
                    );
                }
            }
            watchdog_update();  // both DHT reads can block for ~2 s on a retry

            // On-board DHT11 (Explorer Board, GP0).
            const auto board_result = dht::read(plant::pin::dht11_board, dht::Type::dht11);
            if (board_result.reading) {
                s.board_dht_ok = true;
                s.board_temperature_tenths_c = board_result.reading->temperature_tenths_c;
                s.board_humidity_tenths = board_result.reading->humidity_tenths_percent;
            } else {
                std::printf("DHT11 board read failed: %s\n",
                            dht::failure_name(board_result.failure));
            }
            watchdog_update();

            // Capacitive soil moisture (inverted sensor: handled by the calibration order).
            s.soil_raw = read_adc_average(plant::soil_adc_input);
            s.soil_ok = s.soil_raw != 0 && s.soil_raw != 4095;
            s.soil_percent = plant::control::raw_to_percent(
                s.soil_raw, plant::calibration.soil_dry_raw, plant::calibration.soil_wet_raw);

            // Sunlight sensor, with hot-plug recovery.
            if (!light_sensor_ready) light_sensor_ready = si1151::begin();
            if (light_sensor_ready) {
                if (const auto visible = si1151::read_visible()) {
                    s.light_ok = true;
                    s.light_raw = *visible;
                    s.light_percent = plant::control::raw_to_percent(
                        s.light_raw, plant::calibration.light_dark_raw,
                        plant::calibration.light_bright_raw);
                } else {
                    light_sensor_ready = false;
                }
            }

            plant::control::evaluate(control_state, s, now);
            actuators::set_grow_light(s.grow_duty_percent);
            actuators::update_status(s, telemetry::wifi_up(), now);
            telemetry::update_readings(s, to_ms_since_boot(get_absolute_time()));

            draw_dashboard(graphics, s, telemetry::wifi_up(), telemetry::mqtt_up());
            st7735.update(&graphics);
            print_sample(s);

            sample = s;
            have_sample = true;
            next_sample =
                to_ms_since_boot(get_absolute_time()) + plant::sample_interval_ms;
        }

        if (have_sample && static_cast<std::int32_t>(now - next_publish) >= 0) {
            const bool published = telemetry::publish(sample);
            next_publish = now + (published ? plant::publish_interval_ms : 5000);
        }

        watchdog_update();
        sleep_ms(plant::tick_ms);
    }
}