
# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico_w CACHE STRING "Board type")

# 1. SMART CHECK: Auto-detect if folder is spelled 'pimoroni-pico' or 'pimorino-pico'
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/pimoroni-pico")
    set(PIMORONI_PICO_PATH "${CMAKE_CURRENT_LIST_DIR}/pimoroni-pico" CACHE PATH "Path to Pimoroni Pico library")
elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/pimorino-pico")
    set(PIMORONI_PICO_PATH "${CMAKE_CURRENT_LIST_DIR}/pimorino-pico" CACHE PATH "Path to Pimoroni Pico library")
else()
    message(FATAL_ERROR "Could not find the Pimoroni library folder! Please check your file explorer and verify your folder name matches either pimoroni-pico or pimorino-pico.")
endif()

include(pico_sdk_import.cmake)
include(${PIMORONI_PICO_PATH}/pimoroni_pico_import.cmake)

project(plant_monitor C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

option(USE_SI1151_SENSOR "Read physical SI1151 light sensor" OFF)

# 2. SMART CHECK: Only compile si1151.cpp if the physical file actually exists in your folder
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/si1151.cpp")
    add_executable(plant_monitor
        main.cpp
        si1151.cpp
    )
else()
    add_executable(plant_monitor
        main.cpp
    )
endif()

# Enable the PIO base pin configuration required by Pimoroni Explorer Display
add_compile_definitions(PICO_PIO_USE_GPIO_BASE=1)

# Include Pimoroni library modules
include(common/pimoroni_bus)
include(libraries/bitmap_fonts/bitmap_fonts)
include(libraries/hershey_fonts/hershey_fonts)
include(libraries/pico_graphics/pico_graphics)
include(libraries/pico_explorer/pico_explorer)

# Link everything to your target
target_link_libraries(plant_monitor
    pico_stdlib
    hardware_adc
    hardware_i2c
    pimoroni_bus
    pico_graphics
    pico_explorer
    st7789
)

if(USE_SI1151_SENSOR AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/si1151.cpp")
    target_compile_definitions(plant_monitor PRIVATE USE_SI1151=1)
else()
    target_compile_definitions(plant_monitor PRIVATE USE_SI1151=0)
endif()

pico_enable_stdio_usb(plant_monitor 1)
pico_enable_stdio_uart(plant_monitor 1)
pico_add_extra_outputs(plant_monitor)
