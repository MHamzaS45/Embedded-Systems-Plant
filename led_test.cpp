// Explorer Board (RB-P-XPLR) RGB LED test + Wi-Fi-only indicator.
//
//  1. Boots, tests all 4 GP1 LEDs using Joy-IT's official white / red / blue /
//     green NeoPixel sequence. The four pixels are sent as one WS2812 frame.
//     -> If you see nothing during this step, the problem is power / switch / hardware,
//        not Wi-Fi and not your main firmware.
//  2. Connects to Wi-Fi. The first three pixels stay assigned to temperature,
//     soil and light; only the fourth pixel indicates Wi-Fi and RSSI.
//
// Fill in WIFI_SSID / WIFI_PASSWORD. Leave WIFI_SSID empty to skip Wi-Fi (LEDs stay at full).

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "ws2812.pio.h"

namespace {

// ---- Settings -----------------------------------------------------------------
constexpr const char *WIFI_SSID = "";       // <-- your network
constexpr const char *WIFI_PASSWORD = "";   // <-- your password

constexpr unsigned LED_PIN = 1;             // Explorer Board RGB LEDs are on GP1
constexpr unsigned LED_COUNT = 4;
constexpr int MAX_LEVEL = 255;              // 0..255 overall cap (lower it if too bright)

constexpr int RSSI_STRONG_DBM = -50;        // this or better  -> 100 %
constexpr int RSSI_WEAK_DBM = -90;          // this or worse   -> MIN_PERCENT
constexpr int MIN_PERCENT = 8;              // never fully off while connected
constexpr int DISCONNECTED_PERCENT = 15;    // dim red when offline

// ---- WS2812 driver --------------------------------------------------------------
PIO led_pio = pio0;   // the Wi-Fi chip uses pio1
int led_sm = -1;
std::uint32_t last_gp1_transitions = 0;

struct Rgb { std::uint8_t r, g, b; };
constexpr Rgb WHITE{255, 255, 255};
constexpr Rgb RED{255, 0, 0};
constexpr Rgb BLUE{0, 0, 255};
constexpr Rgb GREEN{0, 255, 0};
constexpr Rgb YELLOW{255, 180, 0};
constexpr Rgb CYAN{0, 255, 255};

// Colour + brightness (0..100 %) -> WS2812 GRB word.
std::uint32_t pack(Rgb c, int percent) {
    percent = std::clamp(percent, 0, 100);
    const std::uint32_t level = static_cast<std::uint32_t>(percent * MAX_LEVEL / 100);  // 0..255
    const std::uint32_t r = c.r * level / 255;
    const std::uint32_t g = c.g * level / 255;
    const std::uint32_t b = c.b * level / 255;
    return (g << 24) | (r << 16) | (b << 8);
}

std::uint32_t sample_gp1_transitions() {
    bool previous = gpio_get(LED_PIN);
    std::uint32_t transitions = 0;
    const absolute_time_t deadline = make_timeout_time_us(180);
    while (!time_reached(deadline)) {
        const bool current = gpio_get(LED_PIN);
        if (current != previous) {
            previous = current;
            ++transitions;
        }
    }
    return transitions;
}

void show(const Rgb (&colours)[LED_COUNT], const int (&brightness)[LED_COUNT]) {
    for (unsigned i = 0; i < LED_COUNT; ++i) {
        pio_sm_put_blocking(led_pio, led_sm, pack(colours[i], brightness[i]));
    }
    last_gp1_transitions = sample_gp1_transitions();
    sleep_us(500);
}

void show(const Rgb (&colours)[LED_COUNT], int percent) {
    const int brightness[LED_COUNT] = {percent, percent, percent, percent};
    show(colours, brightness);
}

void show_all(Rgb colour, int percent) {
    const Rgb all[LED_COUNT] = {colour, colour, colour, colour};
    show(all, percent);
}

void leds_init() {
    led_sm = pio_claim_unused_sm(led_pio, true);
    const unsigned offset = pio_add_program(led_pio, &ws2812_program);
    ws2812_program_init(led_pio, led_sm, offset, LED_PIN, 800000.0f, false);
    gpio_set_input_enabled(LED_PIN, true);
    sleep_us(80);
}

// RSSI (dBm) -> brightness percent.
int signal_percent(int rssi_dbm) {
    if (rssi_dbm >= RSSI_STRONG_DBM) return 100;
    if (rssi_dbm <= RSSI_WEAK_DBM) return MIN_PERCENT;
    const int span = RSSI_STRONG_DBM - RSSI_WEAK_DBM;
    const int pos = rssi_dbm - RSSI_WEAK_DBM;
    return MIN_PERCENT + pos * (100 - MIN_PERCENT) / span;
}

void show_wifi(bool connected, int signal = DISCONNECTED_PERCENT) {
    const Rgb colours[LED_COUNT] = {BLUE, GREEN, YELLOW, connected ? CYAN : RED};
    const int brightness[LED_COUNT] = {100, 100, 100,
                                       connected ? signal : DISCONNECTED_PERCENT};
    show(colours, brightness);
}

bool wifi_connect() {
    std::printf("Connecting to Wi-Fi...\n");
    const int rc = cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD,
                                                      CYW43_AUTH_WPA2_AES_PSK, 15000);
    std::printf("Wi-Fi connect result: %d\n", rc);
    return rc == 0;
}

}  // namespace

int main() {
    stdio_init_all();
    sleep_ms(1000);
    std::printf("C++ LED test running on GP1\n");
    leds_init();

    // ---- Step 1: LED hardware test (before anything else can interfere) ----
    show_all(WHITE, 100); sleep_ms(1000);
    show_all(RED, 100);   sleep_ms(1000);
    show_all(BLUE, 100);  sleep_ms(1000);
    show_all(GREEN, 100); sleep_ms(1000);
    std::printf("LED test done\n");

    // Physical pixel order from GP1/DIN: temperature, soil, light, network.
    // Without Wi-Fi credentials, keep sensor indicators distinct and mark Wi-Fi offline.
    if (WIFI_SSID[0] == '\0') {
        std::printf("No SSID set - sensor LEDs on, Wi-Fi LED red\n");
        unsigned report_count = 0;
        while (true) {
            show_wifi(false);
            if (report_count++ % 10 == 0) {
                std::printf("GP1 frame sent; pad transitions: %lu\n",
                            static_cast<unsigned long>(last_gp1_transitions));
            }
            sleep_ms(100);
        }
    }

    // ---- Step 2: Wi-Fi signal -> brightness ----
    if (cyw43_arch_init()) {
        std::printf("Wi-Fi chip init failed\n");
        show_wifi(false);
        while (true) sleep_ms(1000);
    }
    cyw43_arch_enable_sta_mode();

    show_wifi(false);
    wifi_connect();

    while (true) {
        cyw43_arch_poll();

        const bool up =
            cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP;

        if (up) {
            std::int32_t rssi = 0;
            if (cyw43_wifi_get_rssi(&cyw43_state, &rssi) == 0) {
                const int pct = signal_percent(rssi);
                std::printf("RSSI %d dBm -> %d %%\n", static_cast<int>(rssi), pct);
                show_wifi(true, pct);
            }
        } else {
            std::printf("Wi-Fi down\n");
            show_wifi(false);
            wifi_connect();   // blocks up to 15 s while retrying
        }

        sleep_ms(1000);
    }
}