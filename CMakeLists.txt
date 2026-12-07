cmake_minimum_required(VERSION 3.13)

# Board and SDK ---------------------------------------------------------------
set(PICO_BOARD pico_w)
set(PICO_SDK_PATH "$ENV{USERPROFILE}/.pico-sdk/sdk/2.3.1")
if(NOT PICO_TOOLCHAIN_PATH)
    set(PICO_TOOLCHAIN_PATH "$ENV{USERPROFILE}/.pico-sdk/toolchain/15_2_Rel1")
endif()
set(CMAKE_C_COMPILER "${PICO_TOOLCHAIN_PATH}/bin/arm-none-eabi-gcc.exe")
set(CMAKE_CXX_COMPILER "${PICO_TOOLCHAIN_PATH}/bin/arm-none-eabi-g++.exe")
include(pico_sdk_import.cmake)          # needs PICO_SDK_PATH (env var or -D)
if(NOT PIMORONI_PICO_PATH)
    set(PIMORONI_PICO_PATH "${CMAKE_CURRENT_LIST_DIR}/pimoroni-pico" CACHE PATH "Path to Pimoroni Pico libraries")
endif()
include(pimoroni_pico_import.cmake)     # needs PIMORONI_PICO_PATH (env var or -D)

project(plant_station C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

if(NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/secrets.hpp)
    message(FATAL_ERROR "Copy secrets.hpp.example to secrets.hpp and fill in your Wi-Fi / ThingSpeak credentials.")
endif()

# Pimoroni display stack (ST7735 driver + PicoGraphics) ------------------------
include(common/pimoroni_bus)
include(drivers/st7735/st7735)
include(libraries/pico_graphics/pico_graphics)

add_executable(plant_station
    src/main.cpp
    src/control.cpp
    src/dht.cpp
    src/si1151.cpp
    src/actuators.cpp
    src/telemetry.cpp)

pico_generate_pio_header(plant_station ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)
target_include_directories(plant_station PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/src)

target_link_libraries(plant_station
    pico_stdlib
    hardware_adc hardware_i2c hardware_pwm hardware_pio hardware_sync hardware_watchdog
    pico_cyw43_arch_lwip_poll
    pico_lwip_mqtt
    st7735 pico_graphics)
    
add_executable(led_test src/led_test.cpp)
pico_generate_pio_header(led_test ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)
target_include_directories(led_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/src)
target_link_libraries(led_test pico_stdlib hardware_pio pico_cyw43_arch_lwip_poll)
pico_enable_stdio_usb(led_test 1)
pico_enable_stdio_uart(led_test 0)
pico_add_extra_outputs(led_test)
# USB serial only: the default UART0 pins (GP0/GP1) belong to the Explorer
# Board's DHT11 and RGB LEDs, so the hardware UART must NOT be used for stdio.
pico_enable_stdio_usb(plant_station 1)
pico_enable_stdio_uart(plant_station 0)

pico_add_extra_outputs(plant_station)