#pragma once
// Single source of truth for pins, timing, calibration and thresholds.
// Replaces the old plant_config.hpp + plant_config.h pair.
#include <cstdint>

namespace plant {

constexpr bool external_dht22_enabled = true;  // set true when a DHT22 is connected to GP22

// ---- Pin map: Pico W on the Joy-IT Explorer Board (RB-P-XPLR) --------------
// Board-owned pins (do not reuse): GP0 DHT11, GP1 RGB LEDs, GP2/3/6/17 TFT,
// GP16/18/19 SPI0, GP10/11/14/15 buttons, GP7/8/9/20 servos, GP12/13 UART,
// GP27 buzzer, GP28 relay, GP4/5 I2C. GP21 carries grow-strip data.
// The on-board DHT11 (GP0) is read too: keep its module switch ON.
namespace pin {
constexpr unsigned dht22 = 22;           // external outdoor DHT22
constexpr unsigned dht11_board = 0;      // DHT11 soldered on the Joy-IT Explorer Board
constexpr unsigned soil_adc = 26;        // ADC0, Grove CAPACITIVE soil moisture (yellow wire)
constexpr unsigned grow_light_data = 21; // WS2813 grow-light strip DI
constexpr unsigned buzzer = 27;          // on-board buzzer (passive, PWM tone)
constexpr unsigned status_leds = 1;      // four on-board WS2812 RGB LEDs, DIN
constexpr unsigned i2c_sda = 4;          // Si1151 (Grove sunlight sensor)
constexpr unsigned i2c_scl = 5;
constexpr unsigned tft_bl = 2;
constexpr unsigned tft_dc = 3;
constexpr unsigned tft_res = 6;
constexpr unsigned tft_cs = 17;
constexpr unsigned tft_sck = 18;
constexpr unsigned tft_mosi = 19;
}  // namespace pin

constexpr unsigned soil_adc_input = 0;   // ADC channel for GP26
constexpr unsigned status_led_count = 4;
constexpr int tft_width = 160;
constexpr int tft_height = 128;

// ---- Timing -----------------------------------------------------------------
constexpr std::uint32_t tick_ms = 50;                 // main-loop tick (Wi-Fi poll, beeps)
constexpr std::uint32_t sample_interval_ms = 3000;    // delay after collection before next sample
constexpr std::uint32_t publish_interval_ms = 20000;  // ThingSpeak free tier: >= 15 s
constexpr std::uint32_t watchdog_timeout_ms = 8000;
constexpr unsigned adc_sample_count = 16;

// ---- Calibration (raw counts) ----------------------------------------------
// Pico ADC is 12-bit (0..4095, 3.3 V). CALIBRATE ON HARDWARE (tests T3/T4):
//   soil : dry_raw = capacitive probe in open air, wet_raw = probe in a glass of water.
//          The Grove capacitive sensor is INVERTED: output falls as soil gets wetter,
//          so dry_raw > wet_raw is correct (raw_to_percent handles this).
//   light: dark_raw = sensor covered, bright_raw = bright window / torch (Si1151 counts).
// The values below are PLACEHOLDERS, not measurements.
struct Calibration {
    std::uint16_t soil_dry_raw;
    std::uint16_t soil_wet_raw;
    std::uint16_t light_dark_raw;
    std::uint16_t light_bright_raw;
};
inline constexpr Calibration calibration{3000, 1300, 0, 4000};

// ---- Thresholds with hysteresis --------------------------------------------
struct Thresholds {
    int soil_dry_percent;        // alert below this ...
    int soil_dry_clear_percent;  // ... cleared above this
    int soil_wet_percent;
    int soil_wet_clear_percent;
    int light_low_percent;       // low-light alert below this ...
    int light_low_clear_percent; // ... cleared above this
    int light_bright_percent;
    int light_bright_clear_percent;
    int temp_low_tenths_c;       // 100 = 10.0 C
    int temp_low_clear_tenths_c;
};
inline constexpr Thresholds thresholds{30, 35, 85, 80, 25, 35, 90, 85, 100, 120};

// ---- Grow light and alerts ---------------------------------------------------
constexpr int grow_light_trigger_percent = 5;        // turn strip on below this light reading
constexpr int grow_light_clear_percent = 8;          // turn off above this to prevent flicker
constexpr int grow_light_brightness_percent = 25;    // limits current draw of the 60-pixel strip
constexpr unsigned grow_light_pixel_count = 60;
constexpr std::uint32_t alert_beep_period_ms = 60000;

// field8 alert bit-mask published to ThingSpeak
enum AlertBits : std::uint8_t {
    alert_soil_dry = 1,
    alert_light_low = 2,
    alert_temp_low = 4,
    alert_soil_wet = 8,
    alert_sensor_fault = 16,
};

// ---- Critical alarm thresholds --------------------------------------------
// Values at or below these trigger the buzzer alarm (once per episode).
constexpr int critical_soil_percent = 10;
constexpr int critical_light_percent = 5;
constexpr int critical_temp_tenths_c = 50;     // 5.0 C
constexpr int critical_humidity_tenths = 150;  // 15.0 %
constexpr std::uint32_t critical_alarm_duration_ms = 4000;

// ---- Status LED brightness --------------------------------------------------
// LED brightness = how healthy the variable is (0..100 %), scaled to this maximum.
constexpr int status_led_max_brightness = 255;
// Healthy-sensor LEDs never drop below this score so they stay visibly "alive";
// set to 0 to let a terrible reading switch its LED fully off.
constexpr int status_led_min_score = 20;

// ---- Start-up self tests (0 = skip) ------------------------------------------
constexpr std::uint32_t startup_led_test_ms = 2000;
constexpr std::uint32_t startup_tft_colour_test_ms = 0;  // set e.g. 5000 to check colours

}  // namespace plant