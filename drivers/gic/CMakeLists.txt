target_sources(socfpga_drivers PRIVATE
    arm_gic.c
    arm_gic_reg.c
    socfpga_interrupt.c
    socfpga_interrupt.h
    )

if(SOC STREQUAL "AGILEX72")
    # Agilex72's GIC-700 is GICv4.1 capable, adding VLPI and reserved frames
    # to each redistributor. Agilex5's GIC-500 is GICv3 only.
    target_compile_definitions(socfpga_drivers PUBLIC GICV4)
endif()

target_include_directories(socfpga_drivers PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
