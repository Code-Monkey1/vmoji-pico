# Host-side firmware tests (no Pico SDK).
cmake_minimum_required(VERSION 3.16)
project(vmoji_firmware_tests C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
# For clangd: see tests/firmware/.clangd.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

enable_testing()

set(VMOJI_FW_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../vmoji-fw)

# The firmware's area folders, as in vmoji-fw/CMakeLists.txt (VMOJI_INCLUDE_DIRS).
set(VMOJI_FW_DIRS
    ${VMOJI_FW_ROOT}
    ${VMOJI_FW_ROOT}/board
    ${VMOJI_FW_ROOT}/display
    ${VMOJI_FW_ROOT}/pov
    ${VMOJI_FW_ROOT}/scan
    ${VMOJI_FW_ROOT}/anim
    ${VMOJI_FW_ROOT}/rotation
    ${VMOJI_FW_ROOT}/link
)

# The SDK-free firmware sources (hardware code is not built for the host).
add_library(vmoji_host_core STATIC
    ${VMOJI_FW_ROOT}/pov/volume.c
    ${VMOJI_FW_ROOT}/pov/volume_codec.c
    ${VMOJI_FW_ROOT}/pov/volumes_builtin.c
    ${VMOJI_FW_ROOT}/rotation/rotation_estimator.c
    ${VMOJI_FW_ROOT}/rotation/ir_debounce.c
    ${VMOJI_FW_ROOT}/scan/scan_timing.c
    ${VMOJI_FW_ROOT}/scan/pov_service.c
    ${VMOJI_FW_ROOT}/link/commands.c
    ${VMOJI_FW_ROOT}/display/boot_demo.c
    ${VMOJI_FW_ROOT}/anim/animation.c
    ${VMOJI_FW_ROOT}/anim/anim_player.c
    ${VMOJI_FW_ROOT}/anim/autoshow.c
)
target_include_directories(vmoji_host_core PUBLIC ${VMOJI_FW_DIRS})
target_compile_definitions(vmoji_host_core PUBLIC VMOJI_HOST_TEST=1)
target_compile_options(vmoji_host_core PRIVATE -Wall -Wextra)

add_library(vmoji_test_harness STATIC
    harness/fake_time.c
    harness/fake_platform.c
)
target_include_directories(vmoji_test_harness PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/harness
    ${VMOJI_FW_DIRS}
)
target_link_libraries(vmoji_test_harness PUBLIC vmoji_host_core)

function(vmoji_add_test name src)
    add_executable(${name} ${src})
    target_include_directories(${name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/harness
        ${VMOJI_FW_DIRS}
    )
    target_link_libraries(${name} PRIVATE vmoji_host_core vmoji_test_harness)
    target_compile_definitions(${name} PRIVATE VMOJI_HOST_TEST=1)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

vmoji_add_test(test_geometry unit/test_geometry.c)
vmoji_add_test(test_volume unit/test_volume.c)
vmoji_add_test(test_volumes_builtin unit/test_volumes_builtin.c)
vmoji_add_test(test_volume_codec unit/test_volume_codec.c)
vmoji_add_test(test_rotation_estimator unit/test_rotation_estimator.c)
vmoji_add_test(test_scan_timing unit/test_scan_timing.c)
vmoji_add_test(test_commands unit/test_commands.c)
vmoji_add_test(test_boot_demo unit/test_boot_demo.c)
vmoji_add_test(test_ir_debounce unit/test_ir_debounce.c)
vmoji_add_test(test_core1_cmd unit/test_core1_cmd.c)
vmoji_add_test(test_busy_slot unit/test_busy_slot.c)
vmoji_add_test(test_pov_service integration/test_pov_service.c)
vmoji_add_test(test_pov_anim integration/test_pov_anim.c)
vmoji_add_test(test_animation unit/test_animation.c)
vmoji_add_test(test_anim_player unit/test_anim_player.c)
vmoji_add_test(test_autoshow unit/test_autoshow.c)

# The real playlist, embedded by the same script as the firmware build: every
# asset the Python generator wrote must parse in the C reader (golden check
# across the two implementations of the .vma format).
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(VMOJI_PLAYLIST ${VMOJI_FW_ROOT}/animations/playlist.txt)
file(GLOB VMOJI_ANIMATIONS CONFIGURE_DEPENDS ${VMOJI_FW_ROOT}/animations/*.vma)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/animations_data.c
    COMMAND Python3::Interpreter ${VMOJI_FW_ROOT}/scripts/embed_animations.py
            --playlist ${VMOJI_PLAYLIST}
            --out ${CMAKE_CURRENT_BINARY_DIR}/animations_data.c
    DEPENDS ${VMOJI_FW_ROOT}/scripts/embed_animations.py ${VMOJI_PLAYLIST}
            ${VMOJI_ANIMATIONS}
    VERBATIM)
vmoji_add_test(test_animations_embedded integration/test_animations_embedded.c)
target_sources(test_animations_embedded PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/animations_data.c)

add_executable(protocol_selftest ${CMAKE_CURRENT_LIST_DIR}/../../tools/protocol_selftest.cpp)
target_include_directories(protocol_selftest PRIVATE ${VMOJI_FW_DIRS})
target_compile_options(protocol_selftest PRIVATE -Wall -Wextra)
add_test(NAME protocol_selftest COMMAND protocol_selftest)

# The committed vectors are what the Python tests decode. If the C++ wire format
# changes, this fails until tools/update-protocol-vectors.sh regenerates them,
# which in turn makes the Python tests fail until protocol.py agrees.
add_test(NAME protocol_vectors_current
    COMMAND ${CMAKE_COMMAND}
        -DSELFTEST=$<TARGET_FILE:protocol_selftest>
        -DVECTORS=${CMAKE_CURRENT_LIST_DIR}/../../tools/protocol_vectors.txt
        -P ${CMAKE_CURRENT_LIST_DIR}/check_vectors.cmake)
