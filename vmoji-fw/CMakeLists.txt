# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.3.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(vmoji C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# One translation unit per job, grouped by area (docs/firmware.md, "Code map").
# Listed once: the same list gets the warning flags below.
set(VMOJI_SOURCES
    main.c
    display/matrix.c
    display/boot_demo.c
    pov/volume.c
    pov/volume_codec.c
    pov/volumes_builtin.c
    rotation/rotation_estimator.c
    rotation/rotation_sync.c
    rotation/ir_debounce.c
    scan/scan_timing.c
    scan/pio_scan.c
    scan/pov_service.c
    scan/pov_runtime.c
    anim/animation.c
    anim/anim_player.c
    anim/autoshow.c
    anim/animation_table.c
    )
# The SDK decides which stdio drivers to compile at configure time. Re-run
# CMake when the header changes, so the USB driver and link sources follow their switches.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/MAGIC_FLAGS.h")
foreach(flag VMOJI_USB VMOJI_TELEMETRY)
    if(NOT DEFINED ${flag})
        file(STRINGS MAGIC_FLAGS.h link_flag REGEX "^#define +${flag} +")
        string(REGEX MATCH "^#define +${flag} +([01]) *($|//|/[*])" match "${link_flag}")
        set(${flag} "${CMAKE_MATCH_1}")
    endif()
    if(NOT "${${flag}}" MATCHES "^[01]$")
        message(FATAL_ERROR "${flag} must be 0 or 1")
    endif()
endforeach()
if(VMOJI_TELEMETRY)
    list(APPEND VMOJI_SOURCES
        link/host_link.c
        link/uart_link.c
        link/commands.c
        link/telemetry.cpp
    )
endif()
add_executable(vmoji ${VMOJI_SOURCES})
# Optional -D overrides for separate bench and rotor build directories.
foreach(flag VMOJI_USB VMOJI_TELEMETRY VMOJI_BOOT_MODE ROTATION_HAND_SPIN)
    if(DEFINED ${flag})
        target_compile_definitions(vmoji PRIVATE ${flag}=${${flag}})
    endif()
endforeach()

# Sources include each other's headers by bare name ("volume.h"), so every area
# folder is on the include path. MAGIC_FLAGS.h sits at the top.
set(VMOJI_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/board
    ${CMAKE_CURRENT_LIST_DIR}/display
    ${CMAKE_CURRENT_LIST_DIR}/pov
    ${CMAKE_CURRENT_LIST_DIR}/scan
    ${CMAKE_CURRENT_LIST_DIR}/anim
    ${CMAKE_CURRENT_LIST_DIR}/rotation
    ${CMAKE_CURRENT_LIST_DIR}/link
    )
# animations/ is deliberately not on the include path: an animation named like
# a system header (math, time, string) would shadow it for the whole target.
# anim/animation_table.c includes "animations/playlist.h" from the root instead.
target_include_directories(vmoji PRIVATE ${VMOJI_INCLUDE_DIRS})

# The animations are generated C headers in animations/, included through
# animations/playlist.h by anim/animation_table.c (docs/animations.md). No build
# step: regenerating them is voxelgen's job, and a header made for another
# ANGULAR_SLICES stops the compile with a message saying so.

# Warnings on, but only for our own translation units: the SDK and TinyUSB are
# compiled into this same target and are not warning-clean, so a target-wide
# flag would bury our own diagnostics in someone else's.
set_source_files_properties(${VMOJI_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")

# Build provenance, reported at boot. Regenerated at configure time; a dirty or
# absent git tree degrades to "unknown" rather than failing the build.
set(VMOJI_VERSION "1.2.0")
execute_process(
    COMMAND git rev-parse --short=8 HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE VMOJI_GIT_SHA
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT VMOJI_GIT_SHA)
    set(VMOJI_GIT_SHA "unknown")
endif()
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/vmoji_version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/vmoji_generated/vmoji_version.h
    @ONLY
)
target_include_directories(vmoji PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/vmoji_generated)

# pull in common dependencies
# hardware_adc drives the RP2040 on-die temperature sensor used by telemetry.
# pico_unique_id reports the chip serial, which identifies a specific board.
# pico_multicore / dma / irq support the POV scanner core. (hardware_pio went
# with the PIO step pacing: the scan is timer-paced now, see scan_timing.h.)
target_link_libraries(vmoji
    pico_stdlib
    pico_multicore
    hardware_watchdog
    hardware_dma
    hardware_irq
)

if(VMOJI_TELEMETRY)
    target_link_libraries(vmoji hardware_adc pico_unique_id)
endif()

if (PICO_CYW43_SUPPORTED)
    target_link_libraries(vmoji pico_cyw43_arch_none)
endif()

pico_enable_stdio_usb(vmoji ${VMOJI_USB})
pico_enable_stdio_uart(vmoji 0)

# The USB CDC write blocks while the host is not draining the endpoint. The SDK
# default gives up after half a second, which is an eternity for a scan loop
# whose row dwell is measured in hundreds of microseconds; 1 ms bounds the worst
# case that a stalled host can inflict on the display.
target_compile_definitions(vmoji PRIVATE PICO_STDIO_USB_STDOUT_TIMEOUT_US=1000)

# flash.sh reboots a running board into BOOTSEL. Without this, each time the board also appears as
# the RPI-RP2 drive, the desktop tries to mount it, and the reboot that follows pulls it away mid-
# mount, with error pop-ups. Bit 0 hides the drive on these reboots only: picotool's interface stays,
# and holding the BOOTSEL button still shows the drive.
target_compile_definitions(vmoji PRIVATE PICO_USB_RESET_BOOTSEL_INTERFACE_DISABLE_MASK=1)

# create map/bin/hex file etc.
pico_add_extra_outputs(vmoji)

# add url via pico_set_program_url
