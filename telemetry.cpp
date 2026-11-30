#include "telemetry.hpp"

#include <cstdio>
#include <cstdlib>

#include "lwip/apps/mqtt.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "secrets.hpp"

namespace {
constexpr const char *broker_host = "mqtt3.thingspeak.com";
constexpr std::uint16_t broker_port = 1883;  // plain MQTT; 8883 needs altcp/TLS (see README)
constexpr std::uint32_t wifi_timeout_ms = 30000;
constexpr std::uint32_t dns_timeout_ms = 10000;
constexpr std::uint32_t mqtt_timeout_ms = 15000;
constexpr std::uint32_t backoff_min_ms = 5000;
constexpr std::uint32_t backoff_max_ms = 60000;

enum class State { idle, wifi_connecting, wifi_up, dns_pending, mqtt_connecting, connected };

State state = State::idle;
std::uint32_t now = 0;
std::uint32_t state_since = 0;
std::uint32_t retry_at = 0;
std::uint32_t backoff = backoff_min_ms;
bool dns_done = false;
bool dns_failed = false;

mqtt_client_t *client = nullptr;
ip_addr_t broker_ip;
char topic[48];

const mqtt_connect_client_info_t client_info = {
    secrets::mqtt_client_id, secrets::mqtt_username, secrets::mqtt_password,
    60 /*keep-alive s*/, nullptr, nullptr, 0, 0};

void enter(State next) {
    state = next;
    state_since = now;
}

void fail_and_back_off() {
    if (client && mqtt_client_is_connected(client)) mqtt_disconnect(client);
    retry_at = now + backoff;
    backoff = backoff * 2 > backoff_max_ms ? backoff_max_ms : backoff * 2;
    enter(cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP
              ? State::wifi_up
              : State::idle);
    if (state == State::wifi_up) dns_done = dns_failed = false;
}

void mqtt_connection_cb(mqtt_client_t *, void *, mqtt_connection_status_t status) {
    if (status == MQTT_CONNECT_ACCEPTED) {
        backoff = backoff_min_ms;
        enter(State::connected);
    } else if (state == State::mqtt_connecting || state == State::connected) {
        std::printf("MQTT disconnected (status %d)\n", static_cast<int>(status));
        fail_and_back_off();
    }
}

void dns_cb(const char *, const ip_addr_t *addr, void *) {
    if (addr) { broker_ip = *addr; dns_done = true; }
    else dns_failed = true;
}

void start_mqtt() {
    if (!client) client = mqtt_client_new();
    if (!client) { fail_and_back_off(); return; }
    const err_t err = mqtt_client_connect(client, &broker_ip, broker_port,
                                          mqtt_connection_cb, nullptr, &client_info);
    if (err == ERR_OK) enter(State::mqtt_connecting);
    else { std::printf("mqtt_client_connect failed (%d)\n", static_cast<int>(err)); fail_and_back_off(); }
}

// Fixed-point "21.4" without floating point.
int put_tenths(char *out, std::size_t n, int tenths) {
    const char *sign = tenths < 0 ? "-" : "";
    const int mag = std::abs(tenths);
    return std::snprintf(out, n, "%s%d.%d", sign, mag / 10, mag % 10);
}
}  // namespace

namespace telemetry {
bool init() {
    if (cyw43_arch_init_with_country(CYW43_COUNTRY_FINLAND)) return false;
    cyw43_arch_enable_sta_mode();
    std::snprintf(topic, sizeof topic, "channels/%s/publish", secrets::channel_id);
    now = to_ms_since_boot(get_absolute_time());
    retry_at = now;
    enter(State::idle);
    return true;
}

bool wifi_up() { return state >= State::wifi_up; }
bool mqtt_up() { return state == State::connected; }

void poll(std::uint32_t now_ms) {
    now = now_ms;
    cyw43_arch_poll();

    const int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    if (link == CYW43_LINK_UP) {
        if (state == State::wifi_connecting) { enter(State::wifi_up); dns_done = dns_failed = false; }
    } else if (state >= State::wifi_up) {  // lost the link
        std::printf("Wi-Fi link lost\n");
        fail_and_back_off();
    }

    switch (state) {
    case State::idle:
        if (static_cast<std::int32_t>(now - retry_at) >= 0) {
            std::printf("Connecting to Wi-Fi...\n");
            if (cyw43_arch_wifi_connect_async(secrets::wifi_ssid, secrets::wifi_password,
                                              CYW43_AUTH_WPA2_AES_PSK) == 0) {
                enter(State::wifi_connecting);
            } else {
                retry_at = now + backoff;
            }
        }
        break;
    case State::wifi_connecting:
        if (link < 0 || now - state_since > wifi_timeout_ms) {  // failed / bad auth / timeout
            std::printf("Wi-Fi connect failed (%d)\n", link);
            fail_and_back_off();
        }
        break;
    case State::wifi_up:
        if (static_cast<std::int32_t>(now - retry_at) >= 0) {
            const err_t err = dns_gethostbyname(broker_host, &broker_ip, dns_cb, nullptr);
            if (err == ERR_OK) start_mqtt();
            else if (err == ERR_INPROGRESS) enter(State::dns_pending);
            else fail_and_back_off();
        }
        break;
    case State::dns_pending:
        if (dns_done) start_mqtt();
        else if (dns_failed || now - state_since > dns_timeout_ms) fail_and_back_off();
        break;
    case State::mqtt_connecting:
        if (now - state_since > mqtt_timeout_ms) { std::printf("MQTT timeout\n"); fail_and_back_off(); }
        break;
    case State::connected:
        break;
    }
}

bool publish(const plant::Sample &s) {
    if (state != State::connected || !client || !mqtt_client_is_connected(client)) return false;

    // ThingSpeak fields: 1/2 DHT22 temp/RH, 3 soil %, 4 light %, 5/6 on-board DHT11 temp/RH,
    // 7 grow-light duty %, 8 alert bit-mask. Failed sensors are omitted (field stays unchanged).
    char payload[200];
    int n = 0;
    char buf[12];
    if (s.dht_ok) {
        put_tenths(buf, sizeof buf, s.temperature_tenths_c);
        n += std::snprintf(payload + n, sizeof payload - n, "field1=%s&", buf);
        put_tenths(buf, sizeof buf, s.humidity_tenths);
        n += std::snprintf(payload + n, sizeof payload - n, "field2=%s&", buf);
    }
    n += std::snprintf(payload + n, sizeof payload - n, "field3=%d&", s.soil_percent);
    if (s.light_ok) {
        n += std::snprintf(payload + n, sizeof payload - n, "field4=%d&", s.light_percent);
    }
    if (s.board_dht_ok) {
        put_tenths(buf, sizeof buf, s.board_temperature_tenths_c);
        n += std::snprintf(payload + n, sizeof payload - n, "field5=%s&", buf);
        put_tenths(buf, sizeof buf, s.board_humidity_tenths);
        n += std::snprintf(payload + n, sizeof payload - n, "field6=%s&", buf);
    }
    n += std::snprintf(payload + n, sizeof payload - n,
                       "field7=%d&field8=%u&status=MQTTPUBLISH", s.grow_duty_percent,
                       static_cast<unsigned>(s.alert_mask));
    if (n <= 0 || n >= static_cast<int>(sizeof payload)) return false;

    const err_t err = mqtt_publish(client, topic, payload, static_cast<std::uint16_t>(n),
                                   0 /*QoS 0*/, 0 /*retain*/, nullptr, nullptr);
    if (err != ERR_OK) std::printf("mqtt_publish failed (%d)\n", static_cast<int>(err));
    return err == ERR_OK;
}
}  // namespace telemetry