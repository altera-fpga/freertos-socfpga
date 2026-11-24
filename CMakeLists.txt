cmake_minimum_required(VERSION 3.15.0)

set(FREERTOS_TOP_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(ARCH freertos_aarch64)
include(FetchContent)

string(ASCII 27 Esc)
set(Yellow      "${Esc}[33m")
set(Green       "${Esc}[32m")
set(ColourReset "${Esc}[m")
set(Bold       "${Esc}[1m")

#check host setup
include(${CMAKE_CURRENT_SOURCE_DIR}/tools/host_check.cmake)

if(NOT(SOC STREQUAL "AGILEX3" OR SOC STREQUAL "AGILEX5" OR SOC STREQUAL "AGILEX27"))
    message(FATAL_ERROR
        "SOC must be set explicitly to AGILEX3, AGILEX5, or AGILEX27, "
        "e.g. -DSOC=AGILEX27. Got: '${SOC}'")
endif()

if(SOC STREQUAL "AGILEX5")
    if(NOT(CORE STREQUAL "A55" OR CORE STREQUAL "A76"))
        message(STATUS "Defaulting boot core to CORTEX A55.")
        set(CORE "A55" CACHE STRING "Choose the boot core." FORCE)
    endif()
    add_compile_definitions(AGILEX5)
elseif(SOC STREQUAL "AGILEX3")
    set(CORE "A55" CACHE STRING "Only A55 core." FORCE)
    add_compile_definitions(AGILEX3)
elseif(SOC STREQUAL "AGILEX27")
    set(CORE "A520" CACHE STRING "Only A520 core." FORCE)
    add_compile_definitions(AGILEX27)
endif()


# PLATFORM selects Simics vs hardware
if(NOT (PLATFORM STREQUAL "SIMICS" OR PLATFORM STREQUAL "BOARD"))
    message(STATUS "${Yellow}${Bold}No Platform explicitly specified. Defaulting PLATFORM to SIMICS.${ColourReset}")
    set(PLATFORM "SIMICS" CACHE STRING "SIMICS or BOARD" FORCE)
    add_compile_definitions(SIMICS)
elseif(PLATFORM STREQUAL "BOARD")
    message(STATUS "${Yellow}${Bold}Platform explicitly set to BOARD.${ColourReset}")
    set(PLATFORM "BOARD" CACHE STRING "SIMICS or BOARD" FORCE)
    add_compile_definitions(BOARD)
elseif(PLATFORM STREQUAL "SIMICS")
    message(STATUS "${Yellow}${Bold}Platform explicitly set to SIMICS.${ColourReset}")
    set(PLATFORM "SIMICS" CACHE STRING "SIMICS or BOARD" FORCE)
    add_compile_definitions(SIMICS)
endif()

# Optional: only needed for boards that deviate from the SOC's default wiring.
if(DEFINED BOARD)
    if(BOARD STREQUAL "DE25NANO")
        add_compile_definitions(DE25NANO)
    else()
        message(FATAL_ERROR
            "Unknown BOARD '${BOARD}'. Supported: DE25NANO.")
    endif()
endif()
message(STATUS "Board : ${BOARD}")

include(${CMAKE_CURRENT_SOURCE_DIR}/tools/target_socfpga.cmake)

find_program(TOOLCHAIN ${CMAKE_C_COMPILER} NO_CACHE)
if(NOT TOOLCHAIN)
    message("${Red}Compiler toolchain not found...${ColourReset}")
    message(FATAL_ERROR "${Red}Export toolchain path and run cmake again... ${colourReset}")
endif()

# Default to Release build type
if(NOT CMAKE_BUILD_TYPE)
    message(STATUS "Defaulting build type to Release.")
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build." FORCE)
endif()

#if CMAKE_BUILD_TYPE is Release, manually override the build flags.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(CMAKE_CXX_FLAGS_RELEASE "" CACHE STRING "Release flags" FORCE)
    set(CMAKE_ASM_FLAGS_RELEASE "" CACHE STRING "Release flags" FORCE)
    set(CMAKE_C_FLAGS_RELEASE "" CACHE STRING "Release flags" FORCE)
elseif(CMAKE_BUILD_TYPE STREQUAL "Debug")
    # Debug builds bring up the secondary SMP cores before main() so a debugger
    # can attach to them at main. No effect on single core.
    add_compile_definitions(configSMP_EARLY_CORE_BRINGUP=1)
endif()

message(STATUS "SOC : ${SOC}")
message(STATUS "Core : ${CORE}")
message(STATUS "Core Count : ${CORE_COUNT}")
message(STATUS "Build Type : ${CMAKE_BUILD_TYPE}")
message(STATUS "Platform : ${PLATFORM}")

# ---------------------------------------------------------------------------
# Hypervisor-guest build options
# ---------------------------------------------------------------------------
# Two primary product builds:
#   1) Normal / bare-metal (default): all HV_GUEST_* and HYPERVISOR_GUEST OFF
#   2) Hypervisor guest: -DHYPERVISOR_GUEST=ON (or enable HV_GUEST_* individually)
#
# The three HV_GUEST_* flags are orthogonal and hypervisor-agnostic:
#
#   HV_GUEST_EL1         architectural: guest enters at EL1; skip MSR SP_EL1,
#                        MSR SP_EL0, MSR ICC_SRE_EL2 (those require EL2+).
#   HV_GUEST_BIN         build plumbing: image is a raw .bin at a parametric
#                        IPA (HV_GUEST_LOAD_ADDR / HV_GUEST_MEM_SIZE via
#                        --defsym=); skip SD / QSPI / SOF / PFG image targets.
#   HV_GUEST_NO_CLKMGR   partition policy: clock/reset manager MMIO are NOT
#                        mapped to this guest; compile out clkmgr / rstmgr
#                        touches in the UART LL driver and stub uart_set_baud.
#
# HYPERVISOR_GUEST is a convenience umbrella: when ON it FORCEs all three HV_GUEST_*
# options ON and adds HYPERVISOR_GUEST=1 for HYPERVISOR-specific app glue.
#
# When all four flags are OFF the build is byte-compatible with the normal
# standalone bare-metal image.
option(HV_GUEST_EL1       "Guest enters at EL1 (any AArch64 hypervisor)"                       OFF)
option(HV_GUEST_BIN       "Build as a raw .bin at a parametric IPA (HV_GUEST_LOAD_ADDR/SIZE)" OFF)
option(HV_GUEST_NO_CLKMGR "Clock/reset manager not passed through to this guest"               OFF)
option(HYPERVISOR_GUEST          "Build as a HYPERVISOR hypervisor guest (umbrella: forces all HV_GUEST_*)" OFF)

if(HYPERVISOR_GUEST)
    set(HV_GUEST_EL1       ON CACHE BOOL "Guest enters at EL1 (any AArch64 hypervisor)"                       FORCE)
    set(HV_GUEST_BIN       ON CACHE BOOL "Build as a raw .bin at a parametric IPA (HV_GUEST_LOAD_ADDR/SIZE)" FORCE)
    set(HV_GUEST_NO_CLKMGR ON CACHE BOOL "Clock/reset manager not passed through to this guest"               FORCE)
endif()

# Backwards-compat: -DHYPERVISOR_LOAD_ADDR= / -DHYPERVISOR_MEM_SIZE= mirror onto HV_GUEST_*.
if(DEFINED HYPERVISOR_LOAD_ADDR AND NOT DEFINED HV_GUEST_LOAD_ADDR)
    set(HV_GUEST_LOAD_ADDR "${HYPERVISOR_LOAD_ADDR}" CACHE STRING "Hypervisor-guest load address (IPA)" FORCE)
endif()
if(DEFINED HYPERVISOR_MEM_SIZE AND NOT DEFINED HV_GUEST_MEM_SIZE)
    set(HV_GUEST_MEM_SIZE  "${HYPERVISOR_MEM_SIZE}" CACHE STRING "Hypervisor-guest memory size in bytes" FORCE)
endif()

if(HV_GUEST_BIN)
    if(NOT DEFINED HV_GUEST_LOAD_ADDR)
        set(HV_GUEST_LOAD_ADDR "0x90000000" CACHE STRING "Hypervisor-guest load address (IPA)"   FORCE)
    endif()
    if(NOT DEFINED HV_GUEST_MEM_SIZE)
        set(HV_GUEST_MEM_SIZE  "0x04000000" CACHE STRING "Hypervisor-guest memory size in bytes" FORCE)
    endif()
    # Defer --defsym injection until freertos_socfpga exists so sample ELFs
    # that link the library (via FetchContent) inherit the IPA symbols.
    set(_HV_GUEST_NEED_LINK_DEFSYM TRUE)
    add_compile_definitions(HV_GUEST_BIN=1)
endif()

if(HV_GUEST_EL1)
    add_compile_definitions(HV_GUEST_EL1=1)
endif()

if(HV_GUEST_NO_CLKMGR)
    add_compile_definitions(HV_GUEST_NO_CLKMGR=1)
endif()

if(HYPERVISOR_GUEST)
    add_compile_definitions(HYPERVISOR_GUEST=1)
    message(STATUS "HYPERVISOR_GUEST : ON (umbrella) load=${HV_GUEST_LOAD_ADDR} size=${HV_GUEST_MEM_SIZE}")
else()
    message(STATUS "HYPERVISOR_GUEST : OFF")
endif()
message(STATUS "  HV_GUEST_EL1       : ${HV_GUEST_EL1}")
message(STATUS "  HV_GUEST_BIN       : ${HV_GUEST_BIN}")
message(STATUS "  HV_GUEST_NO_CLKMGR : ${HV_GUEST_NO_CLKMGR}")

include(${CMAKE_CURRENT_SOURCE_DIR}/tools/socfpga_build.cmake)

project(RTOSApp C CXX ASM)


# Permanent FatFs base: always checkout this commit, then apply tools/fatfs.patch
set(FATFS_BASE_COMMIT "0a38fb8")
message(STATUS "FatFs base commit: ${FATFS_BASE_COMMIT}")

# Permanent TinyUSB base: always checkout this commit, then apply tools/tinyusb.patch
set(TINYUSB_BASE_COMMIT "86ad6e56c1700e85f1c5678607a762cfe3aa2f47")
message(STATUS "TinyUSB base commit: ${TINYUSB_BASE_COMMIT}")

add_custom_target(apply_smp_patch ALL
    COMMAND ${CMAKE_COMMAND}
    -DROOT_DIR="${FREERTOS_TOP_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/apply_smp_patch.cmake"
)

add_library(freertos_socfpga STATIC)
if(SOC STREQUAL "AGILEX5")
    target_compile_definitions(freertos_socfpga PUBLIC AGILEX5)
elseif(SOC STREQUAL "AGILEX3")
    target_compile_definitions(freertos_socfpga PUBLIC AGILEX3)
elseif(SOC STREQUAL "AGILEX27")
    target_compile_definitions(freertos_socfpga PUBLIC AGILEX27)
endif()
if(PLATFORM STREQUAL "BOARD")
    target_compile_definitions(freertos_socfpga PUBLIC BOARD)
else()
    target_compile_definitions(freertos_socfpga PUBLIC SIMICS)
endif()


if(PLATFORM STREQUAL "BOARD")
    target_compile_definitions(freertos_socfpga PUBLIC BOARD)
else()
    target_compile_definitions(freertos_socfpga PUBLIC SIMICS)
endif()

# Propagate hypervisor-guest IPA --defsym to every executable that links us
# (samples / demos pull this library via FetchContent).
if(_HV_GUEST_NEED_LINK_DEFSYM)
    target_link_options(freertos_socfpga INTERFACE
        "LINKER:--defsym=HV_GUEST_LOAD_ADDR=${HV_GUEST_LOAD_ADDR}"
        "LINKER:--defsym=HV_GUEST_MEM_SIZE=${HV_GUEST_MEM_SIZE}"
    )
endif()

# Set compile options based on build type
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(freertos_socfpga PUBLIC ${DEFAULT_C_FLAGS_DEBUG})
else()
    target_compile_options(freertos_socfpga PRIVATE ${DEFAULT_C_FLAGS_RELEASE})
endif()

add_subdirectory(FreeRTOS)
add_dependencies(freertos_kernel apply_smp_patch)
add_subdirectory(drivers)

# socfpga_drivers is a separate OBJECT lib and does not inherit
# freertos_socfpga PUBLIC defs, so apply PLATFORM here too.
if(PLATFORM STREQUAL "BOARD")
    target_compile_definitions(socfpga_drivers PUBLIC BOARD)
else()
    target_compile_definitions(socfpga_drivers PUBLIC SIMICS)
endif()

# SDMMC_DEV selects the card(SD/EMMC) init compiled into the SDMMC driver.
if(NOT DEFINED SDMMC_DEV)
    message(WARNING
        "${Yellow}No SDMMC device specified. Defaulting SDMMC_DEV to SD.${ColourReset}")
    set(SDMMC_DEV "SD" CACHE STRING "SD or EMMC" FORCE)
endif()
if(SDMMC_DEV STREQUAL "EMMC")
    target_compile_definitions(socfpga_drivers PUBLIC SDMMC_DEV_EMMC)
elseif(SDMMC_DEV STREQUAL "SD")
    target_compile_definitions(socfpga_drivers PUBLIC SDMMC_DEV_SD)
else()
    message(FATAL_ERROR
        "${Red}SDMMC_DEV must be SD or EMMC. Got '${SDMMC_DEV}'.${ColourReset}")
endif()
message(STATUS "SDMMC device : ${SDMMC_DEV}")

get_property(driver_include_dirs TARGET socfpga_drivers PROPERTY INCLUDE_DIRECTORIES)
target_include_directories(freertos_socfpga PUBLIC ${driver_include_dirs})

if (FREERTOS_FATFS)
    # Must run at configure time: patch creates portable/SOCFPGA/ needed by add_subdirectory().
    execute_process(
        COMMAND ${CMAKE_COMMAND}
            -DROOT_DIR=${FREERTOS_TOP_DIR}
            -DFATFS_BASE_COMMIT=${FATFS_BASE_COMMIT}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/apply_fatfs_patch.cmake
        RESULT_VARIABLE _fatfs_patch_result
        ERROR_VARIABLE  _fatfs_patch_err
    )
    if(NOT _fatfs_patch_result EQUAL 0)
        message(FATAL_ERROR "FatFs patch failed:\n${_fatfs_patch_err}")
    endif()

    # Patch tinyusb before including it (plain git diff, applied with git apply).
    execute_process(
        COMMAND ${CMAKE_COMMAND}
            -DROOT_DIR=${FREERTOS_TOP_DIR}
            -DTINYUSB_BASE_COMMIT=${TINYUSB_BASE_COMMIT}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/apply_tinyusb_patch.cmake
        RESULT_VARIABLE _tinyusb_patch_result
        ERROR_VARIABLE  _tinyusb_patch_err
    )
    if(NOT _tinyusb_patch_result EQUAL 0)
        message(FATAL_ERROR "TinyUSB patch failed:\n${_tinyusb_patch_err}")
    endif()

    # Fatfs depends on tinyusb stack. Build tinyusb first, then fatfs.
    include(${CMAKE_CURRENT_SOURCE_DIR}/tinyusb/hw/bsp/socfpga/family.cmake)

    set(FREERTOS_PLUS_FAT_FETCH_FREERTOS "OFF" CACHE STRING "" FORCE)
    set(FREERTOS_PLUS_FAT_TEST_CONFIGURATION "CUSTOM" CACHE STRING "" FORCE)
    set(FREERTOS_PLUS_FAT_PORT "A_CUSTOM_PORT" CACHE STRING "" FORCE)

    add_subdirectory(FreeRTOS/Fat-Fs/portable/SOCFPGA/)
    add_subdirectory(FreeRTOS/Fat-Fs)
    target_link_libraries(freertos_socfpga freertos_plus_fat freertos_plus_fat_port agilex5-tinyusb)
endif()

if(FREERTOS_LIBFCS)
   #Need the libFCS to be built as static lib
    set(NEED_STATIC_LIB ON)
    add_subdirectory(fcs)

    target_link_libraries(FCS PRIVATE freertos_plus_fat_port_common freertos_plus_fat)
    target_link_libraries(freertos_socfpga FCS)
endif()

if(FREERTOS_LIBRSU)
    #lib RSU library setup
    set(NEED_STATIC_LIB ON)
    add_subdirectory(rsu)

    target_link_libraries(uniLibRSU freertos_plus_fat_port_common freertos_plus_fat)
    target_link_libraries(freertos_socfpga uniLibRSU)
endif()

#link freertos_kernel with freertos_socfpga
target_link_libraries(freertos_socfpga freertos_kernel)

target_sources(freertos_socfpga PRIVATE
    ${MAIN_SOURCE_SRCS}
    $<TARGET_OBJECTS:socfpga_drivers>
    # portStandardLib.c belongs here rather than in freertos_kernel_port because
    # it depends on console_read/fill/signal from socfpga_drivers. Compiling it
    # into freertos_kernel_port embeds it in libfreertos_kernel.a, which is linked
    # after libfreertos_socfpga.a; the GNU linker's single-pass archive scan cannot
    # resolve the back-reference, producing undefined-symbol link errors. Placing
    # it here puts it in the same archive as socfpga_console.c, so the dependency
    # is resolved within a single archive pass.
    ${FREERTOS_TOP_DIR}/FreeRTOS/portable/GCC/ARM_AARCH64/portStandardLib.c
    )
