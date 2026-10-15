idf_component_register(
    SRCS "main.c" "umzug.c" "led.c" "sdr.c" "analyse.c" "regeln.c" "konfig.c" "netz.c" "web.c" "protokoll.c"
         "espsdr/rx_recalibration.c" "espsdr/rx_calibration_state.c"
    INCLUDE_DIRS "." "espsdr"
    EMBED_FILES "www/index.html.gz" "tasmota/partitions-tasmota-umzug.bin"
    REQUIRES esp_wifi esp_phy esp_hw_support esp_system nvs_flash esp_timer esp_event esp_netif
             esp_http_server esp_driver_ledc esp_driver_gpio app_update esp_app_format esp_partition
             esp_rom spi_flash bootloader_support lwip)

# Auslieferung: -D AUSLIEFERUNG=1 baut ohne geheim.h (keine WLAN-Zugangsdaten im Abbild)
if(AUSLIEFERUNG)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE AUSLIEFERUNG=1)
endif()

# Gerät: -D BRETT=athom-e27 (Vorgabe) oder -D BRETT=sp530e
if(NOT DEFINED BRETT)
    set(BRETT "athom-e27")
endif()
configure_file("${CMAKE_CURRENT_LIST_DIR}/bretter/${BRETT}.h" "${CMAKE_CURRENT_BINARY_DIR}/brett/brett.h" COPYONLY)
target_include_directories(${COMPONENT_LIB} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/brett")

# Der RF-Mitschnitt belegt 0x3fca0000..0x3fcc0000; Daten und BSS muessen darunter enden.
target_link_options(${COMPONENT_LIB} INTERFACE
    "-T${CMAKE_CURRENT_LIST_DIR}/espsdr/sram_guard.ld"
    "-Wl,--wrap=chip_v7_set_chan_ana"
    "-Wl,--wrap=set_rx_gain_cal_dc")

# Weboberflaeche: www/index.html wird beim Bauen gzip-komprimiert eingebettet.
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_LIST_DIR}/www/index.html.gz"
    COMMAND gzip -9 -n -c "${CMAKE_CURRENT_LIST_DIR}/www/index.html" > "${CMAKE_CURRENT_LIST_DIR}/www/index.html.gz"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/www/index.html")
add_custom_target(aether_www DEPENDS "${CMAKE_CURRENT_LIST_DIR}/www/index.html.gz")
add_dependencies(${COMPONENT_LIB} aether_www)
