
**Embedded Systems Assignment - IoT Plant Monitoring and Control**

Members: Hamza Sahqani, Kashif Mazhar

A Raspberry Pi Pico W plant-monitoring system that measures soil moisture, ambient light, temperature, and humidity; controls a grow light; reports faults and alarms; presents readings on a local TFT and web dashboard; and optionally publishes telemetry to ThingSpeak through MQTT.

Video Demonstration: https://drive.google.com/file/d/1mrJaNozuh8LTJdL9Q9zhuxfYTTJyJ-4u/view?usp=drivesdk


<p align="center">
  <img src="image-1.png" alt="Smart Plant Care Station system overview" width="800">
</p>

---

## Table of Contents

- [1. Project Summary](#1-project-summary)
- [2. Assignment Objectives](#2-assignment-objectives)
- [3. System Features](#3-system-features)
- [4. Hardware Components](#4-hardware-components)
- [5. System Architecture](#5-system-architecture)
- [6. Pin and Wiring Map](#6-pin-and-wiring-map)
- [7. Software Design](#7-software-design)
- [8. Control Logic and Thresholds](#8-control-logic-and-thresholds)
- [9. Local Dashboard](#9-local-dashboard)
- [10. Cloud Telemetry](#10-cloud-telemetry)
- [11. Repository Structure](#11-repository-structure)
- [12. Build and Installation](#12-build-and-installation)
- [13. Configuration](#13-configuration)
- [14. Running the System](#14-running-the-system)
- [15. Testing and Validation](#15-testing-and-validation)
- [16. Hardware Calibration and Bench Checks](#16-hardware-calibration-and-bench-checks)
- [17. Safety and Security](#17-safety-and-security)
- [18. Known Limitations](#18-known-limitations)
- [19. References](#19-references)

---

## 1. Project Summary

The Verdant Plant Station is an embedded IoT solution built around a Raspberry Pi Pico W and the Joy-IT Explorer Board (RB-P-XPLR). It continuously combines sensor measurements with threshold and hysteresis logic to determine whether the plant environment is healthy.

The system provides:

- live environmental monitoring;
- calibrated soil-moisture and light measurements;
- automatic addressable grow-light control when measured luminosity falls below 5%;
- local TFT status display;
- visual status indicators and audible alarms;
- a browser dashboard available over the local network; and
- optional remote telemetry through MQTT and ThingSpeak.

The implementation separates hardware-independent control logic from board-specific drivers. This allows calibration, hysteresis, and grow-light behavior to be unit-tested on a PC before or independently of hardware testing.

## 2. Assignment Objectives

- Use the Raspberry Pi Pico W and suitable digital, analogue, I2C, PWM, and display interfaces.
- Read and process data from multiple environmental sensors.
- Apply threshold, hysteresis, and sensor-fault logic.
- Control at least 2 actuators according to measured conditions.
- Provide real-time visual and audio feedback.
- Implement reliable serial and network communication.
- Display and retain plant data through a local web interface.
- Publish remote telemetry to a cloud service.
- Separate testable logic from hardware-specific code.
- Document setup, configuration, operation, testing, and limitations.

## 3. System Features

| Feature | Implementation |
|---|---|
| Soil moisture | Grove capacitive soil sensor connected to ADC0 / GP26 |
| Ambient light | Si1151 sunlight sensor over I2C0 / GP4 and GP5 |
| Plant temperature and humidity | External DHT22 on GP22, when enabled |
| Board temperature and humidity | DHT11 module on the Explorer Board / GP0 |
| Grow light | 60-pixel WS2813 strip, data on GP21; on below 5% measured luminosity |
| Local display | 160 x 128 ST7735 TFT over SPI0 |
| Status display | Four GP1 WS2812 RGB LEDs |
| Audio alarm | Passive buzzer on GP27 |
| Local network API | HTTP JSON endpoint on Pico W port 80 |
| Diagnostic Remote telemetry (Diagnostic Purposes) | MQTT to ThingSpeak every 20 seconds |
| Dashboard | React 19 and Vite application polling every 3 seconds |
| Data export | Browser-local history with CSV export |

## 4. Hardware Components

### Required

- Raspberry Pi Pico W
- Joy-IT Explorer Board RB-P-XPLR
- Grove capacitive soil-moisture sensor
- Grove Si1151 sunlight sensor
- 160 x 128 ST7735 TFT 
- Explorer Board RGB LED module and buzzer 
- USB-C supply with sufficient current for the board and connected loads

### Optional

- External DHT22 temperature and humidity sensor on GP22
- 4.7-10 kOhm pull-up resistor for the external DHT22 data line

> Power the 60-pixel strip from a suitably rated external 5 V supply, not the Pico board's 5 V pin. At full white, the strip may draw about 3.6 A. Connect the supply ground to Pico ground, and use a 3.3-to-5 V logic-level shifter on the data line.

## 5. System Architecture

```text
                    ┌─────────────────────────┐
 Soil sensor (ADC) ─┤                         │
 Si1151 (I2C)      ─┤                         ├─ GP21 ── WS2813 grow-light strip
DHT22 / DHT11      ─┤  Raspberry Pi Pico W   │
                    │  Sensor + control logic ├─ GP27 ─ Buzzer
                    │                         ├─ GP1  ─ RGB status LEDs
                    │                         ├─ SPI  ─ TFT dashboard
                    └──────────┬──────────────┘
                               │ Wi-Fi
                 ┌─────────────┴──────────────┐
                 │                            │
          Local HTTP JSON API          MQTT / ThingSpeak
                 │                            │
       React web dashboard            Cloud channel fields
```

The firmware acquires a complete sample every 3 seconds. The control module converts raw sensor counts to percentages, updates hysteresis states, detects faults, calculates the grow-light state, and creates an alert bit-mask.

The telemetry module serves the latest sample on the local network and independently attempts MQTT publication to ThingSpeak.

## 6. Pin and Wiring Map

The exact pin assignments are centralized in [plant_config.hpp](src/plant_config.hpp).

| Interface | Signal | Pico W pin |
|---|---|---|
| ADC soil probe | Sensor analogue output | GP26 / ADC0 |
| I2C0 | Si1151 SDA | GP4 |
| I2C0 | Si1151 SCL | GP5 |
| External DHT22 | Temperature/humidity data | GP22 |
| Board DHT11 | On-board module data | GP0 |
| Grow light strip | WS2813 DI | GP21 |
| Grow light strip | BI | GND (per strip wiring) |
| Buzzer | Passive buzzer output | GP27 |
| Status LEDs | WS2812 DIN | GP1 | 
| TFT | Chip select / data-command / reset / backlight | GP17 / GP3 / GP6 / GP2 |
| TFT SPI0 | Clock / MOSI | GP18 / GP19 |

### Wiring notes

- Keep the Explorer Board DHT11 module switch ON.
- Do not assign GP0, GP1, GP12, GP13, GP27, GP28, or Explorer Board-owned SPI, button, servo, I2C, and TFT pins to other functions.
- The external DHT22 is enabled by default. Set `external_dht22_enabled` to `false` if it is not physically connected.
- The DHT22 data line should use a 4.7-10 kOhm pull-up to 3.3 V when required by the module.
- GP0 is used by the board DHT11 and GP1 by its onboard status LEDs; GP21 is the dedicated grow-strip data pin.
- Power the strip from an external regulated 5 V supply sized for its current draw; tie its ground to Pico ground. Do not feed strip power through the board's 5 V pin.
- Use a 3.3-to-5 V logic-level shifter between GP21 and strip DI. The Pico GPIO must not power the LEDs.
- USB CDC is used for firmware serial output because USB UART pins overlap board functions.

## 7. Software Design

The firmware is written in C++17 and uses the Raspberry Pi Pico SDK 2.3.1.

| Source file | Responsibility |
|---|---|
| [main.cpp](src/main.cpp) | Main loop, sensor sampling, TFT rendering, watchdog, and scheduling |
| [control.cpp](src/control.cpp) | Calibration, hysteresis, grow-light logic, and alert generation |
| [dht.cpp](src/dht.cpp) | DHT11/DHT22 bit-banged single-wire communication |
| [dht_decode.hpp](src/dht_decode.hpp) | Hardware-independent DHT frame decoding |
| [si1151.cpp](src/si1151.cpp) | Si1151 I2C sunlight-sensor reads |
| [actuators.cpp](src/actuators.cpp) | WS2813 grow strip, onboard WS2812 LEDs, and buzzer alarms |
| [telemetry.cpp](src/telemetry.cpp) | Wi-Fi, HTTP API, DNS, and MQTT/ThingSpeak state machine |
| [plant_config.hpp](src/plant_config.hpp) | Pins, timing, calibration, thresholds, and alarm constants |
| [plant_types.hpp](src/plant_types.hpp) | Shared sensor sample structure |

The dashboard is a separate React 19 application in [dashboard/](dashboard/). It polls the Pico W directly, normalizes readings, stores history in browser local storage, and exports selected history as CSV.

## 8. Control Logic and Thresholds

Default thresholds are defined in [plant_config.hpp](src/plant_config.hpp). They are starting values and must be recalibrated for the actual sensor and plant.

| Condition | Trigger | Clear condition |
|---|---|---|
| Soil dry | Soil moisture < 30% | Clear above 35% |
| Soil too wet | Soil moisture > 85% | Clear below 80% |
| Light low | Light < 25% | Clear above 35% |
| Light bright | Light > 90% | Clear below 85% |
| Grow strip | Turn on below 5% luminosity | Turn off above 8% |
| Temperature low | Temperature < 10.0 C | Clear above 12.0 C |

Hysteresis prevents repeated alert changes in the sensor alerts. The grow light:

- turns on immediately when measured luminosity is below 5%;
- stays on until luminosity rises above 8%, or switches off immediately if the light sensor fails; and
- uses 25% strip brightness to limit current draw.

The separate low-light alert still triggers below 25% and clears above 35%. Keep the Si1151 shielded from direct grow-strip light to avoid feedback.

The alert bit-mask is:

| Bit | Meaning |
|---|---|
| 1 | Soil dry |
| 2 | Light low |
| 4 | Temperature low |
| 8 | Soil too wet |
| 16 | Sensor fault |

## 9. Local Dashboard

The Pico W hosts a read-only JSON endpoint:

```text
GET http://<device-ip>/api/readings
```

The endpoint returns sensor validity, raw and calibrated values, grow-strip brightness, alert bits, sample identifiers, timestamps, and Wi-Fi/MQTT status. It also provides CORS headers for a trusted local browser application.

Dashboard setup:

```powershell
cd dashboard
npm ci
New-Item .env.local -ItemType File -Force
```

Set the Pico W IP address in `dashboard/.env.local`:

```dotenv
VITE_SENSOR_DEVICE_URL=http://192.168.1.50
```

Do not append `/api/readings`; the dashboard constructs that path itself.

Start it with:

```powershell
npm run dev
```

For complete instructions and behavior, see [dashboard/README.md](dashboard/README.md).

The dashboard:

- polls the Pico W every 3 seconds;
- records unique samples in browser local storage;
- supports 1-hour, 24-hour, and 7-day chart ranges;
- exports selected history as CSV;
- retains the last successful local history when the device temporarily disconnects;
- uses preview data only when no device URL is configured; and
- never exports preview data as sensor readings.

## 10. Cloud Telemetry

The firmware optionally publishes MQTT data to `mqtt3.thingspeak.com` on port 1883. The free ThingSpeak update limit is approximately one update per 15 seconds; the firmware uses a 20-second interval.

| ThingSpeak field | Payload |
|---|---|
| field1 | DHT22 temperature |
| field2 | DHT22 humidity |
| field3 | Soil moisture percentage |
| field4 | Light level percentage |
| field5 | Board DHT11 temperature |
| field6 | Board DHT11 humidity |
| field7 | Grow-light duty percentage |
| field8 | Alert bit-mask |

Example MQTT topic and payload:

```text
channels/<channel-id>/publish
field1=21.4&field2=53&field3=47&field4=62&field5=22.1&field6=49&field7=80&field8=0&status=MQTTPUBLISH
```

The dashboard does not depend on ThingSpeak. It reads live measurements directly from the Pico W.

## 11. Repository Structure

```text
.
|-- src/
|   |-- main.cpp              # Firmware entry point and UI
|   |-- control.cpp / .hpp    # Pure control logic
|   |-- dht.cpp / .hpp        # DHT11/DHT22 hardware driver
|   |-- dht_decode.hpp        # PC-testable DHT decoder
|   |-- si1151.cpp / .hpp     # Sunlight sensor
|   |-- actuators.cpp / .hpp  # Grow light, LEDs, and buzzer
|   |-- telemetry.cpp / .hpp  # Wi-Fi, HTTP API, and MQTT
|   |-- plant_config.hpp      # Pins, timing, thresholds, and calibration
|   `-- plant_types.hpp       # Shared sample structure
|-- secrets.hpp.example       # Credential template
|-- CMakeLists.txt            # Firmware build targets
|-- tests/                   # Host-side C++ unit tests
|-- dashboard/               # React dashboard
|-- pimoroni-pico/           # Pimoroni display and board libraries
|-- image-1.png              # Project/system overview
|-- build/                   # Generated firmware/build artifacts
```

Do not commit `secrets.hpp`, Wi-Fi credentials, MQTT usernames, or MQTT passwords.

## 12. Build and Installation

### Firmware prerequisites

- Windows: ARM GNU Toolchain and Raspberry Pi Pico SDK
- CMake 3.13 or newer
- Ninja or another CMake-supported build backend
- Pimoroni Pico libraries
- Node.js 20.19+ or 22.12+ for the dashboard

The repository CMake configuration expects:

```text
Pico SDK:       %USERPROFILE%\.pico-sdk\sdk\2.3.1
ARM toolchain:  %USERPROFILE%\.pico-sdk\toolchain\15_2_Rel1
Pimoroni:       .\pimoroni-pico
```

### Configure credentials

Copy [secrets.hpp.example](secrets.hpp.example) to `secrets.hpp`, then fill in the actual Wi-Fi and ThingSpeak MQTT credentials.

### Build the firmware

From the repository root:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target plant_station -j
```

The build produces:

```text
build/plant_station.uf2
build/plant_station.hex
```

### Flash

1. Hold the Pico W BOOTSEL button.
2. Connect it to the computer over USB.
3. Release BOOTSEL after the RPI-RP2 drive appears.
4. Copy `build/plant_station.uf2` onto the drive.

The firmware uses USB serial at 115200 baud.

## 13. Configuration

Edit [plant_config.hpp](src/plant_config.hpp) for pin, timing, threshold, and calibration changes. Sensor raw counts must be replaced with values obtained from the real hardware:

```cpp
inline constexpr Calibration calibration{
    3000, // soil dry raw value
    1300, // soil wet raw value
    0,    // light dark raw value
    4000  // light bright raw value
};
```

For a soil sensor, measure a probe in open air and in a wet/water reference sample. The current Grove capacitive conversion is inverted because the sensor's raw count falls as soil moisture increases.

For the Si1151, measure a covered sensor and a brightly illuminated sensor. Raw counts are not lux values.

## 14. Running the System

1. Connect and configure the required hardware.
2. Flash the firmware.
3. Open a 115200-baud USB serial monitor.
4. Confirm Wi-Fi authentication and an assigned IP address.
5. Find the local API address from the log:

   ```text
   Direct sensor API: http://<device-ip>/api/readings
   ```

6. Set that address in `dashboard/.env.local`.
7. Start the dashboard with `npm run dev`.
8. Keep the browser and Pico W on the same trusted 2.4 GHz network.

For no external DHT22, set `external_dht22_enabled = false`. The onboard DHT11 remains enabled.

## 15. Testing and Validation

### Host-side control tests

Build and run the hardware-independent control tests:

```powershell
g++ -std=c++17 -Isrc tests/test_control.cpp src/control.cpp -o build/test_control.exe
.\build\test_control.exe
```

Build and run the DHT frame-decoding test:

```powershell
g++ -std=c++17 -Isrc tests/test_dht_decode.cpp -o build/test_dht_decode.exe
.\build\test_dht_decode.exe
```

The control tests cover:

- two-point calibration math;
- clamping and inverted ranges;
- soil hysteresis;
- grow-light trigger boundary and sensor-fault behavior;
- sensor-fault fail-safe behavior;
- temperature alerts; and
- alert bit-mask generation.

The DHT decoder test covers valid DHT22 fixed-point decoding and a corrupted frame.

### Dashboard checks

```powershell
cd dashboard
npm run lint
npm run build
node --test tests/*.test.js
```

The dashboard tests cover direct-response normalization, timestamp handling, history deduplication and ordering, CSV serialization, and missing-sensor handling.

### Firmware targets

The firmware also includes a `led_test` target for isolating the on-board LED strip:

```powershell
cmake --build build --target led_test -j
```

## 16. Hardware Calibration and Bench Checks

The following items require physical hardware and measured values; they cannot be fully verified in a software-only or simulation-only build.

| Check | Procedure |
|---|---|
| TFT orientation and colour | Verify 160 x 128 landscape layout and RGB colours. Adjust the ST7735 MADCTL/INVON initialization if necessary. |
| RGB LED colours | Confirm the first four LEDs are red/green/blue/white during the startup test and that the module switch is ON. |
| WS2812 format | Confirm GRB and 800 kHz operation. If colours are reversed, update the LED packing in [actuators.cpp](src/actuators.cpp). |
| Si1151 | Confirm register reads and I2C communication; measure dark and bright endpoints. |
| Soil sensor | Measure dry-air and wet-reference raw values; test several intermediate soil conditions. |
| Grow light | Verify WS2813 colors, GP21 data level shifting, external 5 V supply, and common ground. |
| DHT sensors | Compare serial readings against a calibrated reference and verify pull-up requirements. |
| Wi-Fi | Test on a 2.4 GHz WPA2-Personal network; reserve the Pico W DHCP address or update the dashboard environment file. |
| Watchdog | Disconnect sensors or network services and confirm recovery from failure states. |

Current calibration values in [plant_config.hpp](src/plant_config.hpp) are placeholders. Hardware-specific measurements must replace them before the system is considered calibrated.

## 17. Safety and Security

- The HTTP sensor API is unauthenticated and intended only for a trusted local network. (Not HTTPs obviously)
- Do not expose port 80 to the public internet.
- The local dashboard should be served over local HTTP because browser mixed-content rules prevent an HTTPS page from reading a plain-HTTP Pico W endpoint.
- MQTT uses plain TCP on port 1883 in this build. Wi-Fi credentials and MQTT credentials travel without application-level TLS.
- TLS on port 8883 requires additional lwIP ALTCP/mbedTLS configuration and was not enabled in the submitted build.
- Keep the grow-light supply outside the Pico W circuit and ensure a common ground.
- `secrets.hpp` is git-ignored and must never be included in screenshots or source submissions.

## 18. Known Limitations

- Calibration constants are placeholders until measured on the final hardware.
- The external DHT22 and the onboard DHT11 may briefly block the main loop during reads.
- The direct HTTP API is unauthenticated and has no public-network protection.
- MQTT uses plain text and is therefore unsuitable for untrusted networks.
- Browser live data is stored locally rather than in a database.
- HTTP dashboards cannot directly access the Pico W's plain-HTTP API without a stable connection.
- TFT and LED electrical behavior must be verified after final assembly.
- ThingSpeak may reject updates or retain the previous field if the MQTT update interval is too short or a sensor read fails.


## 19. References

- Raspberry Pi Pico and Pico W SDK documentation
- Raspberry Pi Pico Examples: Wi-Fi, lwIP, MQTT, and Pico W
- Joy-IT RB-P-XPLR Explorer Board documentation and examples
- Pimoroni Pico C++ libraries
- Grove capacitive soil-moisture sensor documentation
- Si1151 datasheet and I2C register documentation
- Aosong DHT11 and DHT22 datasheets
- ThingSpeak MQTT API documentation
- React and Vite documentation

---

