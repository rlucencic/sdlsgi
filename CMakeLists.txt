# sdlsgi: Silicon Graphics' IRIS Indigo R3000 (IP12) with SDL 3.
#
#   cmake -S . -B build -G Ninja && cmake --build build
#   build/sdlsgi --help
#
# The workstation and its CPU are esp32sgi's (../esp32sgi/components/sgi
# and mips, platform independent: the Tab5's project, which comes first by
# the user's order), the serial chip and the terminal esp32emu's, the
# runtime sdlemu's (../sdlemu), cloned side by side with esp32emu
# (../esp32emu) as for every sdl* machine.
cmake_minimum_required(VERSION 3.21)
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
file(GLOB MIPS_SOURCES CONFIGURE_DEPENDS "${ESP32SGI_DIR}/components/mips/*.c")
add_executable(sdlsgi
    src/main.c
    src/settings.c
    ${SGI_SOURCES}
    ${MIPS_SOURCES})
target_include_directories(sdlsgi PRIVATE
    src
    "${ESP32SGI_DIR}/components/sgi/include"
    "${ESP32SGI_DIR}/components/mips/include")
target_compile_definitions(sdlsgi PRIVATE MIPS_III)
# The R3010 follows FCR31's rounding mode through <fenv.h> (as esp32sgi's
# components/mips/CMakeLists.txt)
set_source_files_properties("${ESP32SGI_DIR}/components/mips/mips_fpu.c" PROPERTIES COMPILE_OPTIONS "${SDLEMU_STRICT_FP}")
# The serial chip, the terminal on serial port 1, the SCSI targets, the
# disks' free space (esp32emu's, shared with esp32sun) and the network
# behind the Ethernet (esp32emu's usernet)
sdlemu_add_cores(sdlsgi z8530 term scsi wd33c93 diskspace usernet dsp56k)
target_link_libraries(sdlsgi PRIVATE sdlemu)
sdlemu_runtime_dlls(sdlsgi)
sdlemu_warnings(sdlsgi)

install(TARGETS sdlsgi)
