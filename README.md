
>!NOTE
> Next revision due on Sunday 6 Dec 2026

# Smart Plant Care Station firmware (Pico W Board)

![alt text](image-1.png)

## Build (compile-checked with Pico SDK 2.1.1, arm-none-eabi-gcc 13.2)
```
git clone --recurse-submodules https://github.com/raspberrypi/pico-sdk.git
git clone https://github.com/pimoroni/pimoroni-pico.git
export PICO_SDK_PATH=$PWD/pico-sdk PIMORONI_PICO_PATH=$PWD/pimoroni-pico
cp secrets.hpp.example secrets.hpp        # fill in Wi-Fi + ThingSpeak MQTT device credentials
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
```
Hold BOOTSEL, plug in USB, copy `build/plant_station.uf2` to the RPI-RP2 drive. Serial log: USB CDC at 115200.

Host unit test of the control logic (no hardware): `g++ -std=c++17 -I. tests/test_control.cpp control.cpp -o t && ./t`

## Pins (Joy-IT RB-P-XPLR)
GP26 soil (ADC0) | GP4/GP5 Si1151 I2C | GP22 DHT22 | GP21 grow-light MOSFET gate (PWM) | GP27 buzzer | GP1 RGB LEDs | TFT: GP2/3/6/17/18/19.
Keep the board's on-board DHT11 module ON (it uses GP0). Disable any external module sharing GP21, GP22 or GP26.
The external DHT22 is disabled by default; set `external_dht22_enabled` in `plant_config.hpp` to `true` when it is connected to GP22.

## Bench checks (cannot be verified without the hardware)
1. **TFT colours/orientation**: Pimoroni's ST7735 init (inverted, landscape) is used on the 160x128 panel. If colours look inverted or the image is shifted, adjust the init in a copy of the driver (`MADCTL`, `INVON`) or use Joy-IT's ST7735 library.
2. **RGB LEDs**: assumed WS2812-compatible, GRB, 800 kHz (the manual's example uses NeoPixel). If the colours are swapped, change `pack()` in `actuators.cpp`.
3. **Si1151**: register sequence is the one from your original file; compare with Seeed's Si115x library if `read_visible()` always fails. Raw counts are NOT lux: calibrate `light_dark_raw` / `light_bright_raw`.
4. **Calibration** (`plant_config.hpp`): soil dry/wet raw, light dark/bright raw. Defaults are placeholders.
5. **MOSFET**: IRLZ44N is specified from 4 V gate drive; verify V(DS) and temperature at 3.3 V gate (test T6).
6. **TLS**: this build uses plain MQTT on port 1883 (credentials travel unencrypted). For 8883 enable LWIP_ALTCP_TLS/mbedtls as in pico-examples `pico_w/wifi/mqtt`.

## ThingSpeak payload
`channels/<id>/publish`  `field1=temp&field2=hum&field3=soil%&field4=light%&field5=soilRaw&field6=lightRaw&field7=growDuty&field8=alerts&status=MQTTPUBLISH`
alerts bit-mask: 1 soil dry, 2 light low, 4 temp low, 8 soil too wet, 16 sensor fault. Free accounts: one update per 15 s (firmware uses 20 s).
