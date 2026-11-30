
// Smart Plant Care Station - Raspberry Pi Pico W on the Joy-IT Explorer Board.
// Sensors : DHT22 (GP22), Grove soil moisture (ADC0/GP26), Grove sunlight Si1151 (I2C0 GP4/GP5)
// Outputs : grow light via N-MOSFET PWM (GP21), buzzer (GP27), 4 RGB LEDs (GP1), 1.8" TFT (SPI0)
// Cloud   : MQTT -> ThingSpeak (see telemetry.cpp, secrets.hpp)

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "bulbasaur_image.hpp"
#include "actuators.hpp"
#include "control.hpp"
#include "dht22.hpp"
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
// Bulbasaur image rendering
// Assumes the source image is RGB332.
// -----------------------------------------------------------------------------

int image_palette[256];
bool image_palette_initialized = false;

void init_image_palette(PicoGraphics &g) {
    if (image_palette_initialized) {
        return;
    }

    for (int i = 0; i < 256; ++i) {
        const int r = ((i >> 5) & 0x07) * 255 / 7;
        const int green = ((i >> 2) & 0x07) * 255 / 7;
        const int b = (i & 0x03) * 255 / 3;

        image_palette[i] = g.create_pen(r, green, b);
    }

    image_palette_initialized = true;
}
// -----------------------------------------------------------------------------
/* BULBASAUR SPRITE DRAWING
Nearest-neighbour scaling keeps the sprite crisp.
*/
// -----------------------------------------------------------------------------

void draw_bulbasaur_scaled(PicoGraphics &g, int x, int y,
                           int width, int height) {
    for (int dy = 0; dy < height; ++dy) {
        for (int dx = 0; dx < width; ++dx) {
            const int source_x =
                dx * bulbasaur_image::width / width;

            const int source_y =
                dy * bulbasaur_image::height / height;

            const std::uint8_t pixel =
                bulbasaur_image::pixels[
                    source_y * bulbasaur_image::width + source_x
                ];

            // The source is already packed RGB332.
            g.set_pen(static_cast<int>(pixel));
            g.pixel(Point(x + dx, y + dy));
        }
    }
}

void draw_bulbasaur(PicoGraphics &g) {
    draw_bulbasaur_scaled(
        g, 0, 0,
        plant::tft_width,
        plant::tft_height
    );
}


// -----------------------------------------------------------------------------
// TFT dashboard
// -----------------------------------------------------------------------------

void test_tft_colours(PicoGraphics &g, ST7735 &display) {
    const int red   = g.create_pen(255, 0, 0);
    const int green = g.create_pen(0, 255, 0);
    const int blue  = g.create_pen(0, 0, 255);
    const int white = g.create_pen(255, 255, 255);
    const int black = g.create_pen(0, 0, 0);

    g.set_pen(black);
    g.clear();

    g.set_pen(red);
    g.rectangle(Rect(0, 0, 80, 64));

    g.set_pen(green);
    g.rectangle(Rect(80, 0, 80, 64));

    g.set_pen(blue);
    g.rectangle(Rect(0, 64, 80, 64));

    g.set_pen(white);
    g.rectangle(Rect(80, 64, 80, 64));

    display.update(&g);
}

void draw_dashboard(PicoGraphics &g,
                    const plant::Sample &s,
                    bool wifi,
                    bool mqtt) {

    const int black = g.create_pen(0, 0, 0);
    const int white = g.create_pen(255, 255, 255);
    const int green = g.create_pen(46, 204, 113);
    const int red = g.create_pen(231, 76, 60);
    const int amber = g.create_pen(255, 170, 0);
    const int cyan = g.create_pen(80, 200, 255);

    g.set_pen(black);
    g.clear();
    g.set_font("bitmap8");

    char line[40];

    // Header and small Bulbasaur mascot.
    g.set_pen(cyan);
    g.text("BULBASAUR'S PLANT MONITOR", Point(4, 3), 125, 2);

    draw_bulbasaur_scaled(g, 132, 2, 24, 24);

    // Air temperature and humidity.
    if (s.dht_ok) {
        const int t = s.temperature_tenths_c;

        std::snprintf(
            line,
            sizeof(line),
            "Air %s%d.%dC RH %u%%",
            t < 0 ? "-" : "",
            std::abs(t) / 10,
            std::abs(t) % 10,
            static_cast<unsigned>(s.humidity_tenths / 10)
        );

        g.set_pen(
            (s.alert_mask & plant::alert_temp_low) ? red : white
        );
    } else {
        std::snprintf(line, sizeof(line), "Air sensor FAIL");
        g.set_pen(red);
    }

    g.text(line, Point(4, 30), plant::tft_width, 1);

    // Soil moisture.
    std::snprintf(
        line,
        sizeof(line),
        "Soil  %3d%% %s",
        s.soil_percent,
        plant::control::soil_status(s.soil_percent)
    );

    g.set_pen(
        (s.alert_mask & (plant::alert_soil_dry | plant::alert_soil_wet))
            ? red
            : green
    );

    g.text(line, Point(4, 49), plant::tft_width, 2);

    // Sunlight level.
    if (s.light_ok) {
        std::snprintf(
            line,
            sizeof(line),
            "Light %3d%% %s",
            s.light_percent,
            plant::control::light_status(s.light_percent)
        );

        g.set_pen(
            (s.alert_mask & plant::alert_light_low) ? amber : green
        );
    } else {
        std::snprintf(line, sizeof(line), "Light sensor FAIL");
        g.set_pen(red);
    }

    g.text(line, Point(4, 74), plant::tft_width, 2);

    // Grow-light output.
    std::snprintf(
        line,
        sizeof(line),
        "Grow light: %3d%%",
        s.grow_duty_percent
    );

    g.set_pen(s.grow_duty_percent > 0 ? amber : white);
    g.text(line, Point(4, 101), plant::tft_width, 1);

    // Network status.
    std::snprintf(
        line,
        sizeof(line),
        "WiFi:%s Cloud:%s",
        wifi ? "OK" : "--",
        mqtt ? "OK" : "--"
    );

    g.set_pen(mqtt ? green : (wifi ? amber : red));
    g.text(line, Point(4, 115), plant::tft_width, 1);
}

// -----------------------------------------------------------------------------
// Sensor helpers
// -----------------------------------------------------------------------------

std::uint16_t read_adc_average(unsigned input) {
    std::uint32_t total = 0;

    adc_select_input(input);

    for (unsigned i = 0; i < plant::adc_sample_count; ++i) {
        total += adc_read();
    }

    return static_cast<std::uint16_t>(
        total / plant::adc_sample_count
    );
}

void print_tenths(std::int16_t tenths) {
    int value = tenths;

    if (value < 0) {
        std::putchar('-');
        value = -value;
    }

    std::printf("%d.%d", value / 10, value % 10);
}

void print_sample(const plant::Sample &s) {
    if (s.dht_ok) {
        std::printf("Temperature: ");
        print_tenths(s.temperature_tenths_c);

        std::printf(
            " C | Humidity: %u.%u %%",
            static_cast<unsigned>(s.humidity_tenths / 10),
            static_cast<unsigned>(s.humidity_tenths % 10)
        );
    } else {
        std::printf("DHT22 read failed");
    }

    std::printf(
        " | Soil: %u raw, %d%% %s",
        static_cast<unsigned>(s.soil_raw),
        s.soil_percent,
        plant::control::soil_status(s.soil_percent)
    );

    if (s.light_ok) {
        std::printf(
            " | Light: %u raw, %d%% %s",
            static_cast<unsigned>(s.light_raw),
            s.light_percent,
            plant::control::light_status(s.light_percent)
        );
    } else {
        std::printf(" | Light: Si1151 read failed");
    }

    std::printf(
        " | Grow: %d%% | alerts: 0x%02x\n",
        s.grow_duty_percent,
        static_cast<unsigned>(s.alert_mask)
    );
}

}  // namespace

// -----------------------------------------------------------------------------
// Main
// -----------------------------------------------------------------------------

int main() {
    stdio_init_all();

    // 1. Initialise outputs in safe states.
    actuators::init();
    actuators::test_leds();
    sleep_ms(2000);
    actuators::set_grow_light(0);

    // 2. Reset the TFT using GP6.
    gpio_init(plant::pin::tft_res);
    gpio_set_dir(plant::pin::tft_res, GPIO_OUT);

    gpio_put(plant::pin::tft_res, false);
    sleep_ms(20);

    gpio_put(plant::pin::tft_res, true);
    sleep_ms(120);

    ST7735 st7735(
        plant::tft_width,
        plant::tft_height,
        SPIPins{
            spi0,
            plant::pin::tft_cs,
            plant::pin::tft_sck,
            plant::pin::tft_mosi,
            PIN_UNUSED,
            plant::pin::tft_dc,
            plant::pin::tft_bl
        }
    );

    PicoGraphics_PenRGB332 graphics(
        st7735.width,
        st7735.height,
        nullptr
    );

    // 3. Startup splash screen.
    graphics.set_pen(graphics.create_pen(255, 255, 255));
    graphics.clear();

    draw_bulbasaur(graphics);
    st7735.update(&graphics);

    sleep_ms(3000);

    // 4. Initialise sensors.
    dht22::init(plant::pin::dht22);

    adc_init();
    adc_gpio_init(plant::pin::soil_adc);

    bool light_sensor_ready = si1151::begin();

    if (!light_sensor_ready) {
        std::printf(
            "Si1151 not found at 0x53 - check Grove wiring\n"
        );
    }

    test_tft_colours(graphics, st7735);
    sleep_ms(10000);

    // 5. Initialise network and watchdog.
    if (!telemetry::init()) {
        std::printf("Wi-Fi chip init failed - running offline\n");
    }

    watchdog_enable(plant::watchdog_timeout_ms, true);

    // 6. Application state.
    plant::control::State control_state;
    plant::Sample sample;

    bool have_sample = false;

    std::uint32_t next_sample = 0;
    std::uint32_t next_publish = 0;

    // 7. Main application loop.
    while (true) {
        const std::uint32_t now =
            to_ms_since_boot(get_absolute_time());

        // Network processing.
        telemetry::poll(now);

        // Non-blocking buzzer/alarm timing.
        actuators::tick(now);

        // -------------------------------------------------------------
        // Sensor sampling and control
        // -------------------------------------------------------------
        if (static_cast<std::int32_t>(now - next_sample) >= 0) {
            next_sample = now + plant::sample_interval_ms;

            plant::Sample s;

            // DHT22.
            if (const auto dht = dht22::read(plant::pin::dht22)) {
                s.dht_ok = true;
                s.temperature_tenths_c = dht->temperature_tenths_c;
                s.humidity_tenths = dht->humidity_tenths_percent;
            }

            // Soil moisture.
            s.soil_raw = read_adc_average(plant::soil_adc_input);

            s.soil_percent = plant::control::raw_to_percent(
                s.soil_raw,
                plant::calibration.soil_dry_raw,
                plant::calibration.soil_wet_raw
            );

            // Sunlight sensor, with hot-plug recovery.
            if (!light_sensor_ready) {
                light_sensor_ready = si1151::begin();
            }

            if (light_sensor_ready) {
                if (const auto visible = si1151::read_visible()) {
                    s.light_ok = true;
                    s.light_raw = *visible;

                    s.light_percent = plant::control::raw_to_percent(
                        s.light_raw,
                        plant::calibration.light_dark_raw,
                        plant::calibration.light_bright_raw
                    );
                } else {
                    light_sensor_ready = false;
                }
            }

            // Evaluate thresholds, hysteresis and grow-light control.
            plant::control::evaluate(control_state, s, now);

            // Apply grow-light PWM.
            actuators::set_grow_light(s.grow_duty_percent);

            // Update RGB LEDs and critical alarm logic.
            actuators::update_status(
                s,
                telemetry::wifi_up(),
                telemetry::mqtt_up(),
                now
            );

            // Refresh TFT dashboard.
            draw_dashboard(
                graphics,
                s,
                telemetry::wifi_up(),
                telemetry::mqtt_up()
            );

            st7735.update(&graphics);

            // USB serial diagnostics.
            print_sample(s);

            // Save latest sample for cloud publishing.
            sample = s;
            have_sample = true;
        }

        // -------------------------------------------------------------
        // ThingSpeak publishing
        // -------------------------------------------------------------
        if (have_sample &&
            static_cast<std::int32_t>(now - next_publish) >= 0) {

            const bool published = telemetry::publish(sample);

            // Retry after 5 seconds on failure.
            // On success, respect the ThingSpeak publishing interval.
            next_publish = now + (
                published
                    ? plant::publish_interval_ms
                    : 5000
            );
        }

        // Feed watchdog and wait for next loop iteration.
        watchdog_update();
        sleep_ms(plant::tick_ms);
    }
}
