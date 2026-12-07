#include "telemetry.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "lwip/apps/mqtt.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/tcp.h"
#include "pico/cyw43_arch.h"
#include "pico/rand.h"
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
constexpr std::uint32_t wifi_auth =
    secrets::wifi_password[0] == '\0' ? CYW43_AUTH_OPEN : CYW43_AUTH_WPA2_AES_PSK;

enum class State { idle, wifi_connecting, wifi_up, dns_pending, mqtt_connecting, connected };

State state = State::idle;
std::uint32_t now = 0;
std::uint32_t state_since = 0;
std::uint32_t retry_at = 0;
std::uint32_t http_retry_at = 0;
std::uint32_t backoff = backoff_min_ms;
bool dns_done = false;
bool dns_failed = false;
bool cyw43_initialized = false;
bool onboard_led_on = false;
bool sensor_http_ip_announced = false;
bool have_sample = false;
std::uint32_t sample_id = 0;
std::uint32_t boot_id = 0;
std::uint32_t sample_time_ms = 0;
plant::Sample latest_sample;
tcp_pcb *sensor_http_listener = nullptr;

mqtt_client_t *client = nullptr;
ip_addr_t broker_ip;
char topic[48];

const mqtt_connect_client_info_t client_info = {
    secrets::mqtt_client_id, secrets::mqtt_username, secrets::mqtt_password,
    60 /*keep-alive s*/, nullptr, nullptr, 0, 0};

void set_onboard_led(bool on) {
    if (!cyw43_initialized || onboard_led_on == on) return;
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
    onboard_led_on = on;
}

void update_onboard_led() {
    const bool wifi_connected = state >= State::wifi_up;
    const bool blink_on = ((now / 500) % 2) == 0;
    set_onboard_led(wifi_connected || blink_on);
}

void enter(State next) {
    state = next;
    state_since = now;
}

void fail_and_back_off() {
    if (client) mqtt_disconnect(client);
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

struct HttpClient {
    char request[1024]{};
    std::size_t request_size = 0;
};

int make_sensor_json(char *out, std::size_t capacity) {
    char temperature[16] = "null";
    char humidity[16] = "null";
    char board_temperature[16] = "null";
    char board_humidity[16] = "null";
    char soil_raw[16] = "null";
    char soil[16] = "null";
    char light_raw[16] = "null";
    char light[16] = "null";

    if (latest_sample.dht_ok) {
        put_tenths(temperature, sizeof temperature, latest_sample.temperature_tenths_c);
        put_tenths(humidity, sizeof humidity, latest_sample.humidity_tenths);
    }
    if (latest_sample.board_dht_ok) {
        put_tenths(board_temperature, sizeof board_temperature,
                   latest_sample.board_temperature_tenths_c);
        put_tenths(board_humidity, sizeof board_humidity, latest_sample.board_humidity_tenths);
    }
    if (latest_sample.soil_ok) {
        std::snprintf(soil_raw, sizeof soil_raw, "%u",
                      static_cast<unsigned>(latest_sample.soil_raw));
        std::snprintf(soil, sizeof soil, "%d", latest_sample.soil_percent);
    }
    if (latest_sample.light_ok) {
        std::snprintf(light_raw, sizeof light_raw, "%u",
                      static_cast<unsigned>(latest_sample.light_raw));
        std::snprintf(light, sizeof light, "%d", latest_sample.light_percent);
    }

    return std::snprintf(
        out, capacity,
        "{\"bootId\":%lu,\"sampleId\":%lu,\"sampledAtMs\":%lu,\"uptimeMs\":%lu,"
        "\"temperature\":%s,\"humidity\":%s,"
        "\"boardTemperature\":%s,\"boardHumidity\":%s,"
        "\"soilRaw\":%s,\"soil\":%s,"
        "\"lightRaw\":%s,\"light\":%s,"
        "\"growDuty\":%d,\"alerts\":%u,\"wifiConnected\":%s,\"mqttConnected\":%s}",
        static_cast<unsigned long>(boot_id), static_cast<unsigned long>(sample_id),
        static_cast<unsigned long>(sample_time_ms), static_cast<unsigned long>(now),
        temperature, humidity, board_temperature,
        board_humidity, soil_raw, soil, light_raw, light, latest_sample.grow_duty_percent,
        static_cast<unsigned>(latest_sample.alert_mask),
        state >= State::wifi_up ? "true" : "false",
        state == State::connected ? "true" : "false");
}

err_t send_http_response(tcp_pcb *pcb, const char *status, const char *content_type,
                         const char *body) {
    char response[1024];
    const std::size_t body_size = std::strlen(body);
    const int response_size = std::snprintf(
        response, sizeof response,
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %u\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Accept\r\n"
        "Access-Control-Allow-Private-Network: true\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n"
        "%s",
        status, content_type, static_cast<unsigned>(body_size), body);
    if (response_size < 0 || response_size >= static_cast<int>(sizeof response)) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }

    const err_t write_result =
        tcp_write(pcb, response, static_cast<std::uint16_t>(response_size), TCP_WRITE_FLAG_COPY);
    if (write_result != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    if (tcp_output(pcb) != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    const err_t close_result = tcp_close(pcb);
    if (close_result != ERR_OK) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    return ERR_OK;
}

void finish_http_request(tcp_pcb *pcb, HttpClient *client) {
    tcp_arg(pcb, nullptr);
    tcp_recv(pcb, nullptr);
    tcp_err(pcb, nullptr);
    delete client;
}

err_t http_receive(void *arg, tcp_pcb *pcb, pbuf *packet, err_t err) {
    auto *client = static_cast<HttpClient *>(arg);
    if (err != ERR_OK) {
        if (packet) pbuf_free(packet);
        tcp_arg(pcb, nullptr);
        tcp_recv(pcb, nullptr);
        tcp_err(pcb, nullptr);
        delete client;
        return err;
    }
    if (!packet) {
        finish_http_request(pcb, client);
        if (tcp_close(pcb) != ERR_OK) {
            tcp_abort(pcb);
            return ERR_ABRT;
        }
        return ERR_OK;
    }

    tcp_recved(pcb, packet->tot_len);
    const std::size_t remaining = sizeof client->request - client->request_size - 1;
    const auto copied = static_cast<std::uint16_t>(
        std::min<std::size_t>(packet->tot_len, remaining));
    pbuf_copy_partial(packet, client->request + client->request_size, copied, 0);
    client->request_size += copied;
    client->request[client->request_size] = '\0';
    const bool too_large = copied != packet->tot_len;
    pbuf_free(packet);

    if (too_large) {
        finish_http_request(pcb, client);
        return send_http_response(pcb, "431 Request Header Fields Too Large",
                                  "application/json", "{\"error\":\"request_too_large\"}");
    }
    if (!std::strstr(client->request, "\r\n\r\n")) return ERR_OK;

    const bool options = std::strncmp(client->request, "OPTIONS ", 8) == 0;
    const bool readings = std::strncmp(client->request, "GET /api/readings", 17) == 0 &&
                          (client->request[17] == ' ' || client->request[17] == '?');
    finish_http_request(pcb, client);

    if (options) return send_http_response(pcb, "204 No Content", "application/json", "");
    if (!readings) {
        return send_http_response(pcb, "404 Not Found", "application/json",
                                  "{\"error\":\"not_found\"}");
    }
    if (!have_sample) {
        return send_http_response(pcb, "503 Service Unavailable", "application/json",
                                  "{\"error\":\"readings_not_ready\"}");
    }

    char body[640];
    const int body_size = make_sensor_json(body, sizeof body);
    if (body_size < 0 || body_size >= static_cast<int>(sizeof body)) {
        return send_http_response(pcb, "500 Internal Server Error", "application/json",
                                  "{\"error\":\"response_too_large\"}");
    }
    return send_http_response(pcb, "200 OK", "application/json", body);
}

void http_error(void *arg, err_t) {
    delete static_cast<HttpClient *>(arg);
}

err_t http_accept(void *, tcp_pcb *pcb, err_t err) {
    if (err != ERR_OK || !pcb) return err;
    auto *client = new (std::nothrow) HttpClient;
    if (!client) {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    tcp_arg(pcb, client);
    tcp_recv(pcb, http_receive);
    tcp_err(pcb, http_error);
    return ERR_OK;
}

bool start_sensor_http_server() {
    tcp_pcb *pcb = tcp_new();
    if (!pcb) {
        std::printf("Sensor HTTP server: tcp_new failed\n");
        return false;
    }
    const err_t bind_result = tcp_bind(pcb, IP_ADDR_ANY, 80);
    if (bind_result != ERR_OK) {
        std::printf("Sensor HTTP server: bind failed (%d)\n", static_cast<int>(bind_result));
        tcp_close(pcb);
        return false;
    }

    sensor_http_listener = tcp_listen(pcb);
    if (!sensor_http_listener) {
        std::printf("Sensor HTTP server: listen failed\n");
        return false;
    }
    tcp_accept(sensor_http_listener, http_accept);
    std::printf("Direct sensor HTTP API listening on port 80\n");
    return true;
}

void announce_sensor_http_address() {
    if (sensor_http_ip_announced || state < State::wifi_up) return;
    const ip4_addr_t *address = netif_ip4_addr(&cyw43_state.netif[CYW43_ITF_STA]);
    if (ip4_addr_isany_val(*address)) return;
    std::printf("Direct sensor API: http://%s/api/readings\n", ip4addr_ntoa(address));
    sensor_http_ip_announced = true;
}
}  // namespace

namespace telemetry {
bool init() {
    if (cyw43_arch_init_with_country(CYW43_COUNTRY_FINLAND)) return false;
    cyw43_initialized = true;
    set_onboard_led(true);
    boot_id = get_rand_32();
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
    if (!cyw43_initialized) return;
    cyw43_arch_poll();

    const int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    if (link != CYW43_LINK_UP) sensor_http_ip_announced = false;
    if (link == CYW43_LINK_UP) {
        if (state == State::idle || state == State::wifi_connecting) {
            enter(State::wifi_up);
            dns_done = dns_failed = false;
        }
    } else if (state >= State::wifi_up) {  // lost the link
        std::printf("Wi-Fi link lost\n");
        fail_and_back_off();
    }

    if (link == CYW43_LINK_UP && !sensor_http_listener &&
        static_cast<std::int32_t>(now - http_retry_at) >= 0) {
        start_sensor_http_server();
        http_retry_at = now + backoff_min_ms;
    }

    switch (state) {
    case State::idle:
        if (static_cast<std::int32_t>(now - retry_at) >= 0) {
            std::printf("Connecting to Wi-Fi...\n");
            if (cyw43_arch_wifi_connect_async(secrets::wifi_ssid, secrets::wifi_password,
                                              wifi_auth) == 0) {
                enter(State::wifi_connecting);
            } else {
                std::printf("Wi-Fi join request failed; retrying in %lu ms\n",
                            static_cast<unsigned long>(backoff));
                retry_at = now + backoff;
                backoff = backoff * 2 > backoff_max_ms ? backoff_max_ms : backoff * 2;
            }
        }
        break;
    case State::wifi_connecting:
        if (link < 0 || now - state_since > wifi_timeout_ms) {  // failed / bad auth / timeout
            std::printf("Wi-Fi connect failed (status %d)%s; retrying in %lu ms\n", link,
                        link == CYW43_LINK_BADAUTH ? " - check password/security" :
                        link == CYW43_LINK_NONET ? " - check 2.4 GHz SSID/range" : "",
                        static_cast<unsigned long>(backoff));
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

    announce_sensor_http_address();
    update_onboard_led();
}

void update_readings(const plant::Sample &sample, std::uint32_t sampled_at_ms) {
    latest_sample = sample;
    sample_time_ms = sampled_at_ms;
    ++sample_id;
    have_sample = true;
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