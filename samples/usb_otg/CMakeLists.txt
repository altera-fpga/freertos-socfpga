cmake_minimum_required(VERSION 3.5...3.28)

#define these for qspi image generation

include(${CMAKE_CURRENT_SOURCE_DIR}/../common/download_dep.cmake)

include(FetchContent)

set(FREERTOS_FATFS y)
set(FREERTOS_USB y)
set(FREERTOS_TCPIP n)
set(FREERTOS_LIBRSU n)
set(FREERTOS_LIBFCS n)

# Optional TinyUSB debug level (e.g. -DTUSB_DEBUG=2) to print assert locations
if(DEFINED TUSB_DEBUG)
    add_compile_definitions(CFG_TUSB_DEBUG=${TUSB_DEBUG})
endif()

FetchContent_Declare(
    freertos
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/../../
)

# Get the freertos repo
FetchContent_MakeAvailable(freertos)

# project
project(usb_otg_sample C CXX ASM)

set(LINKER_SCRIPT "${freertos_SOURCE_DIR}/lscript.ld")
include(${freertos_SOURCE_DIR}/tools/target_socfpga.cmake)

# target
add_executable(${PROJECT_NAME}.elf)

# This executable is created outside the fetched FreeRTOS project, so
# top-level add_compile_definitions() calls are not inherited. Propagate the
# SoC (and, for boards that need it, the BOARD) selection explicitly.
if(SOC STREQUAL "AGILEX5")
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE AGILEX5)
endif()
if(DEFINED BOARD AND BOARD STREQUAL "DE25NANO")
    # DE25-Nano routes UART1 instead of UART0; see FreeRTOSConfig.h.
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE DE25NANO)
endif()

#Add image generation
generate_bin_file(${PROJECT_NAME}.elf)
add_sd_image(${PROJECT_NAME}.elf)
add_qspi_image(${PROJECT_NAME}.elf)

# link to the baremetal library
target_link_libraries(${PROJECT_NAME}.elf
    PRIVATE freertos_socfpga
)

file(GLOB SAMPLE_SRCS ./*.c)
# sources
target_sources(${PROJECT_NAME}.elf
    PRIVATE main.c
    ${SAMPLE_SRCS}
    ${freertos_SOURCE_DIR}/tinyusb/apps/usb_main.c
    ${freertos_SOURCE_DIR}/tinyusb/apps/msc_app.c
)



# specify linker script
target_link_options(${PROJECT_NAME}.elf PRIVATE
    -T${LINKER_SCRIPT}
)
