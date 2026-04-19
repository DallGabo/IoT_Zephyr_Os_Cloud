cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(hello_world)

target_include_directories(app PRIVATE 
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# mbedTLS heap to SRAM1
zephyr_linker_sources(SECTIONS boards/mbedtls_heap.ld)
zephyr_include_directories(boards)

# Compatibility shim: eswifi offload driver uses old ZSOCK_TLS_CREDENTIAL_* names,
# which were renamed to TLS_CREDENTIAL_* in newer Zephyr. Apply globally so the
# driver compiles without modifying Zephyr source.
zephyr_compile_definitions(
    ZSOCK_TLS_CREDENTIAL_NONE=TLS_CREDENTIAL_NONE
    ZSOCK_TLS_CREDENTIAL_CA_CERTIFICATE=TLS_CREDENTIAL_CA_CERTIFICATE
    ZSOCK_TLS_CREDENTIAL_SERVER_CERTIFICATE=TLS_CREDENTIAL_SERVER_CERTIFICATE
    ZSOCK_TLS_CREDENTIAL_PUBLIC_CERTIFICATE=TLS_CREDENTIAL_PUBLIC_CERTIFICATE
    ZSOCK_TLS_CREDENTIAL_PRIVATE_KEY=TLS_CREDENTIAL_PRIVATE_KEY
    ZSOCK_TLS_CREDENTIAL_PSK=TLS_CREDENTIAL_PSK
    ZSOCK_TLS_CREDENTIAL_PSK_ID=TLS_CREDENTIAL_PSK_ID
)

target_sources(app PRIVATE
    src/main.c
    src/sensor_thread.c
    src/sensor_driver.c
    src/telemetry_codec.c
    src/mqtt_client_if.c
    src/mqtt_thread.c
    src/wifi_mgr.c
)