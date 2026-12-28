cmake_minimum_required(VERSION 3.22.1)
project("macrobridge")

add_executable(libmacrobridge.so macro_bridge.c)
target_link_libraries(libmacrobridge.so log)