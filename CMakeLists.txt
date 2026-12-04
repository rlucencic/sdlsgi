# sdlsgi: Silicon Graphics' IRIS Indigo R3000 (IP12) with SDL 3.
#
#   cmake -S . -B build -G Ninja && cmake --build build
#   build/sdlsgi --help
#
# The workstation is esp32sgi's (../esp32sgi/components/sgi, platform
# independent: the Tab5's project, which comes first by the user's order),
# the runtime sdlemu's (../sdlemu), cloned side by side with esp32emu
# (../esp32emu) as for every sdl* machine.
cmake_minimum_required(VERSION 3.20)
project(sdlsgi C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

set(ESP32SGI_DIR "${CMAKE_CURRENT_LIST_DIR}/../esp32sgi" CACHE PATH "esp32sgi checkout: the workstation")
if(NOT EXISTS "${ESP32SGI_DIR}/components/sgi/include/sgi.h")
    message(FATAL_ERROR "No esp32sgi at ${ESP32SGI_DIR}: clone it beside sdlsgi")
endif()

add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../sdlemu" sdlemu)

file(GLOB SGI_SOURCES CONFIGURE_DEPENDS "${ESP32SGI_DIR}/components/sgi/*.c")
add_executable(sdlsgi
    src/main.c
    src/settings.c
    ${SGI_SOURCES})
target_include_directories(sdlsgi PRIVATE
    src
    "${ESP32SGI_DIR}/components/sgi/include")
target_link_libraries(sdlsgi PRIVATE sdlemu)
target_compile_options(sdlsgi PRIVATE -Wall -Wextra -Wno-unused-parameter)

install(TARGETS sdlsgi)
