set(CC_PREFIX aarch64-none-elf-)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR "arm64")
set(CMAKE_CROSSCOMPILING True)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_AR ${CC_PREFIX}ar CACHE STRING "AR" FORCE)
set(CMAKE_C_COMPILER  ${CC_PREFIX}gcc CACHE STRING "CC" FORCE)
set(CMAKE_ASM_COMPILER ${CC_PREFIX}gcc CACHE STRING "AS" FORCE)
set(CMAKE_CXX_COMPILER ${CC_PREFIX}g++ CACHE STRING "CXX" FORCE)

set(ToolchainPrefix ${CC_PREFIX} CACHE STRING "Toolchain prefix." FORCE)
set(ToolchainObjdump ${CC_PREFIX}objdump CACHE STRING "Objdump executable." FORCE)
set(ToolchainObjdumpFlags -SCdtx CACHE STRING "Objdump flags." FORCE)

set(CMAKE_FIND_LIBRARY_SUFFIXES ".a")
set(CMAKE_EXE_LINKER_FLAGS "-static-libgcc -static-libstdc++")
set(OBJECT_GEN_FLAGS "-ffunction-sections -fdata-sections")

set(CMAKE_OBJCOPY ${CC_PREFIX}objcopy)
set(CMAKE_OBJDUMP ${CC_PREFIX}objdump)

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
  set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
   set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
   set(CMAKE_ASM_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
endif()

set(LIBRARY_OUTPUT_PATH  ${CMAKE_BINARY_DIR}/lib)

set(DEFAULT_C_FLAGS_SECURITY -D_FORTIFY_SOURCE=2  CACHE STRING "Security build flags." FORCE)
set(DEFAULT_C_FLAGS_SECURITY_STRONG ${DEFAULT_C_FLAGS_SECURITY} -z noexecstack -fvisibility=hidden CACHE STRING "Strong Security build flags." FORCE)
set(DEFAULT_C_FLAGS_CLEAN_CODE -ffunction-sections -fdata-sections -fno-zero-initialized-in-bss -mstrict-align CACHE STRING "Code cleanliness build flags." FORCE)
set(DEFAULT_C_FLAGS_WARNINGS -Werror -Wall -Wextra -Wformat-security -Wformat -Wno-sign-compare -Wno-maybe-uninitialized -Wno-int-to-pointer-cast -Wno-stringop-truncation -Wno-array-bounds CACHE STRING "Warning build flags." FORCE)
if(CORE STREQUAL "A76")
    set(DEFAULT_C_FLAGS_PROCESSOR_TUNE -march=armv8-a+crc -mtune=cortex-a76 CACHE STRING "processor tuning build flags" FORCE)
    add_compile_definitions(configBOOT_CORE=2)
elseif(CORE STREQUAL "A520")
    set(DEFAULT_C_FLAGS_PROCESSOR_TUNE -march=armv9-a+nosve -mcpu=cortex-a520+nosve CACHE STRING "processor tuning build flags" FORCE)
    add_compile_definitions(configBOOT_CORE=0)
else()
    set(DEFAULT_C_FLAGS_PROCESSOR_TUNE -march=armv8-a+crc -mtune=cortex-a55 CACHE STRING "processor tuning build flags" FORCE)
    add_compile_definitions(configBOOT_CORE=0)
endif()

# Make the SOC selection visible to the compiler here as well as in the
# top-level CMakeLists.txt. Each sample is a standalone project that pulls
# FreeRTOS in as a subproject, so definitions scoped to that subproject do not
# reach the sample's own sources, which also need to know the target SOC.
if(SOC STREQUAL "AGILEX5" OR SOC STREQUAL "AGILEX3" OR SOC STREQUAL "AGILEX27")
    add_compile_definitions(${SOC})
else()
    message(FATAL_ERROR
        "SOC must be set explicitly to AGILEX3, AGILEX5, or AGILEX27, "
        "e.g. -DSOC=AGILEX27. Got: '${SOC}'")
endif()

# Memory origins for lscript.ld, resolved via linker --defsym since MEMORY
# ORIGIN values must be compile-time constants, not C/ASM macros.
if(SOC STREQUAL "AGILEX27")
    set(SOCFPGA_SRAM_RO_ORIGIN 0x80080000)
    set(SOCFPGA_SRAM_ORIGIN    0x80180000)
    add_compile_definitions(AGILEX27)
    set(XSPI_DATA_LANES 1 CACHE STRING "xSPI flash data lanes: 1, 2, 4 or 8")
    add_compile_definitions(XSPI_DATA_LANES=${XSPI_DATA_LANES})
    set(XSPI_OCTAL_MODE 118 CACHE STRING "xSPI 8-lane protocol: 118 (888 OPI is not supported)")
    add_compile_definitions(XSPI_OCTAL_MODE=${XSPI_OCTAL_MODE})
elseif(SOC STREQUAL "AGILEX3")
    set(SOCFPGA_SRAM_RO_ORIGIN 0x82000000)
    set(SOCFPGA_SRAM_ORIGIN    0x82100000)
    add_compile_definitions(AGILEX3)
else()
    set(SOCFPGA_SRAM_RO_ORIGIN 0x82000000)
    set(SOCFPGA_SRAM_ORIGIN    0x82100000)
    add_compile_definitions(AGILEX5)
endif()

# Samples include this file from their own CMake project, so the SOC macro
# in the top-level CMakeLists.txt does not reach sample sources.
if(SOC STREQUAL "AGILEX27")
    add_compile_definitions(AGILEX27)
elseif(SOC STREQUAL "AGILEX3")
    add_compile_definitions(AGILEX3)
elseif(SOC STREQUAL "AGILEX5")
    add_compile_definitions(AGILEX5)
endif()

add_link_options(
    -Wl,--defsym,SRAM_RO_ORIGIN=${SOCFPGA_SRAM_RO_ORIGIN}
    -Wl,--defsym,SRAM_ORIGIN=${SOCFPGA_SRAM_ORIGIN}
)

set(DEFAULT_C_FLAGS_DEBUG -O0 -g3 -DGUEST ${DEFAULT_C_FLAGS_SECURITY} ${DEFAULT_C_FLAGS_WARNINGS} ${DEFAULT_C_FLAGS_CLEAN_CODE} ${DEFAULT_C_FLAGS_PROCESSOR_TUNE} -DCONFIG_FREERTOS_DROP_MISSED_TICKS_ON_DEBUG )

set(DEFAULT_C_FLAGS_RELEASE -O2 ${DEFAULT_C_FLAGS_SECURITY_STRONG} ${DEFAULT_C_FLAGS_WARNINGS} ${DEFAULT_C_FLAGS_CLEAN_CODE} ${DEFAULT_C_FLAGS_PROCESSOR_TUNE} )

set(FREERTOS_CONFIG_HEADER_PATH ${CMAKE_CURRENT_SOURCE_DIR}/FreeRTOS/Demo/SOCFPGA)

if(NOT WIN32)
  string(ASCII 27 Esc)
  set(ColourReset "${Esc}[m")
  set(ColourBold  "${Esc}[1m")
  set(Red         "${Esc}[31m")
  set(Green       "${Esc}[32m")
  set(Yellow      "${Esc}[33m")
  set(Blue        "${Esc}[34m")
  set(White       "${Esc}[37m")
  set(BoldRed     "${Esc}[1;31m")
  set(BoldGreen   "${Esc}[1;32m")
  set(BoldYellow  "${Esc}[1;33m")
  set(BoldBlue    "${Esc}[1;34m")
  set(BoldWhite   "${Esc}[1;37m")
endif()

message(STATUS "${BoldWhite}Host System     :  ${CMAKE_SYSTEM_NAME}${ColourReset}")
message(STATUS "${BoldWhite}C COMPILER      :  ${CMAKE_C_COMPILER}${ColourReset}")

set(CORE_COUNT 4 CACHE STRING "Number of cores to allocate stacks for")
set(NUM_CORES ${CORE_COUNT})

# SMP build: On pairs both cores of the boot core's cluster
# (A55 -> cores 0,1 ; A76 -> cores 2,3). See FreeRTOSConfigSmp.h.
string(TOUPPER "${SMP}" SMP_ENABLED)
if(SMP_ENABLED STREQUAL "ON" OR SMP_ENABLED STREQUAL "1" OR SMP_ENABLED STREQUAL "TRUE" OR SMP_ENABLED STREQUAL "YES")
    add_compile_definitions(configSMP_BUILD=1)
    message(STATUS "${BoldGreen}SMP build       :  ON  (pairing ${CORE} cluster)${ColourReset}")
else()
    add_compile_definitions(configSMP_BUILD=0)
    message(STATUS "${BoldWhite}SMP build       :  OFF${ColourReset}")
endif()

# HSMP build: Expects manual selection of cores from A55 and A76 clusters in FreeRTOSConfigSmp.h for HSMP testing.
string(TOUPPER "${HSMP}" HSMP_ENABLED)
if(HSMP_ENABLED STREQUAL "ON" OR HSMP_ENABLED STREQUAL "1" OR HSMP_ENABLED STREQUAL "TRUE" OR HSMP_ENABLED STREQUAL "YES")
    add_compile_definitions(configHSMP_BUILD=1)
    message(STATUS "${BoldGreen}HSMP build      :  ON  (manual core selection in FreeRTOSConfigSmp.h)${ColourReset}")
else()
    add_compile_definitions(configHSMP_BUILD=0)
    message(STATUS "${BoldWhite}HSMP build       :  OFF${ColourReset}")
endif()

add_link_options( -Wl,--defsym,_NUM_CORE=${NUM_CORES} )

add_link_options(
    -Wl,--wrap=__retarget_lock_init
    -Wl,--wrap=__retarget_lock_init_recursive
    -Wl,--wrap=__retarget_lock_close
    -Wl,--wrap=__retarget_lock_close_recursive
    -Wl,--wrap=__retarget_lock_acquire
    -Wl,--wrap=__retarget_lock_acquire_recursive
    -Wl,--wrap=__retarget_lock_try_acquire
    -Wl,--wrap=__retarget_lock_try_acquire_recursive
    -Wl,--wrap=__retarget_lock_release
    -Wl,--wrap=__retarget_lock_release_recursive
    -Wl,-gc-sections
    -Wl,--print-memory-usage
    -Wl,-Map=${PROJECT_BINARY_DIR}/${PROJECT_NAME}.map
    -static
    --specs=nosys.specs
    -z noexecstack
)
