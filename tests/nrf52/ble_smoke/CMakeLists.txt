cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ble_smoke)

if(NOT DEFINED BUILD_ID)
  set(BUILD_ID "local")
endif()
set(HF_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)

target_sources(app PRIVATE src/main.c ${HF_ROOT}/nrf/ble/hal_port_ble.c)
target_include_directories(app PRIVATE ${HF_ROOT}/include)
target_compile_definitions(app PRIVATE
  TARGET_NRF52 HF_ENABLE_BLE=1
  BUILD_ID="${BUILD_ID}" BUILD_VENDOR="nrf52" BUILD_TEST="ble_smoke")
