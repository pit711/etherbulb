# Etherbulb — Lampe, die Funk sichtbar macht (ESP32-C3), SDR aus ESPARGOS ESP-SDR.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(etherbulb)
