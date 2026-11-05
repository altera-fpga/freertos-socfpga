cmake_minimum_required(VERSION 3.5...3.28)

if(NOT SOC STREQUAL "AGILEX27")
    message(FATAL_ERROR "qspi_dma_sample is only supported on AGILEX27 (SOC=${SOC})")
endif()

#define these for qspi image generation

include(${CMAKE_CURRENT_SOURCE_DIR}/../../common/download_dep.cmake)

include(FetchContent)

set(FREERTOS_FATFS n)
set(FREERTOS_USB n)
set(FREERTOS_TCPIP n)
set(FREERTOS_LIBRSU n)
set(FREERTOS_LIBFCS n)

FetchContent_Declare(
    freertos
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/../../../
)

# Get the freertos repo
FetchContent_MakeAvailable(freertos)
FetchContent_GetProperties(freertos)

# project
project(qspi_dma_sample C CXX ASM)

set(LINKER_SCRIPT "${freertos_SOURCE_DIR}/lscript.ld")
include(${freertos_SOURCE_DIR}/tools/target_socfpga.cmake)

# target
add_executable(${PROJECT_NAME}.elf)

set(XSPI_ACMD_MODE PIO CACHE STRING "xSPI Auto Command submode: PIO or CDMA")
if(XSPI_ACMD_MODE STREQUAL "CDMA")
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE XSPI_ACMD_CDMA=1)
elseif(XSPI_ACMD_MODE STREQUAL "PIO")
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE XSPI_ACMD_CDMA=0)
else()
    message(FATAL_ERROR "XSPI_ACMD_MODE must be PIO or CDMA (got ${XSPI_ACMD_MODE})")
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
    PRIVATE ${SAMPLE_SRCS}
)

# specify linker script
target_link_options(${PROJECT_NAME}.elf PRIVATE
    -T${LINKER_SCRIPT}
)
