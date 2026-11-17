THIS_MK_ABSPATH := $(abspath $(lastword $(MAKEFILE_LIST)))
THIS_MK_DIR := $(dir $(THIS_MK_ABSPATH))

# Enable pipefail for all commands
SHELL=/bin/bash -o pipefail

# Enable second expansion
.SECONDEXPANSION:

# Clear all built in suffixes
.SUFFIXES:

NOOP :=
SPACE := $(NOOP) $(NOOP)
COMMA := ,
HOSTNAME := $(shell hostname)

##############################################################################
# Environment check
##############################################################################


##############################################################################
# Configuration
##############################################################################
PYTHON3 ?= python3
VENV_DIR := venv
VENV_PY := $(VENV_DIR)/bin/python
VENV_PIP := $(VENV_DIR)/bin/pip
ifneq ($(https_proxy),)
PIP_PROXY := --proxy $(https_proxy)
else
PIP_PROXY :=
endif
VENV_PIP_INSTALL := $(VENV_PIP) install $(PIP_PROXY) --no-cache-dir --timeout 120 --retries 20 --trusted-host pypi.org --trusted-host files.pythonhosted.org

CMAKE_COMMAND = cmake

# Colour Configurations
ESC := $(shell printf '\033')
YELLOW := $(ESC)[33m
RED := $(ESC)[31m
RESET := $(ESC)[0m

#Doxygen output path
DOXYGEN_PATH := docs

RED   := $(shell printf '\033[31m')
GREEN := $(shell printf '\033[32m')
YELLOW := $(shell printf '\033[33m')
RESET  := $(shell printf '\033[0m')
BOLD  := $(shell printf '\033[1m')

# Natural Docs (read-only site install; we only ever read from it)
NATURALDOCS_HOME    := /p/psg/ctools/naturaldocs/1.4/platform
NATURALDOCS_BIN     := $(NATURALDOCS_HOME)/NaturalDocs
# Our own writable dirs (project dir holds Menu.txt + build cache)
NATURALDOCS_OUT     := docs_naturaldocs
NATURALDOCS_PROJECT := .naturaldocs
# Source tree(s) to document (each becomes its own -i flag)
NATURALDOCS_SRC     := drivers samples FreeRTOS/Demo/SOCFPGA/apps
# NOTE: ND uses "basic language support" for C, so only files that contain
# Natural Docs comments (e.g. drivers/uart, drivers/i2c) appear in the output.
# Sub-dirs to skip while scanning (each becomes its own -xi flag; e.g. build)
NATURALDOCS_EXCLUDE :=

#Specify build type
BUILD_TYPE ?= Release

#Specify boot core
CORE ?= A55
RSU_TYPE ?= rsu_sdcard

#Specify SOC
SOC ?= AGILEX5
# Warn when SOC was not given on the command line or in the environment.
ifeq ($(origin SOC),file)
$(warning $(YELLOW)$(BOLD)SOC not specified, defaulting to AGILEX5. Pass SOC=AGILEX5, SOC=AGILEX3 or SOC=AGILEX27 to select explicitly.$(RESET))
endif


#Specify PLATFORM
PLATFORM ?= SIMICS
# Warn when PLATFORM was not given on the command line or in the environment.
ifeq ($(origin PLATFORM),file)
$(warning $(YELLOW)$(BOLD)PLATFORM not specified, defaulting to SIMICS. Pass PLATFORM=SIMICS or PLATFORM=BOARD to select explicitly.$(RESET))
endif

#Specify PLATFORM
PLATFORM ?= SIMICS
# Warn when PLATFORM was not given on the command line or in the environment.
ifeq ($(origin PLATFORM),file)
$(warning PLATFORM not specified, defaulting to SIMICS. Pass PLATFORM=SIMICS or PLATFORM=BOARD to select explicitly.)
endif

# SDMMC card compiled into the driver. Defaults to SD.
SDMMC_DEV ?= SD
ifeq ($(origin SDMMC_DEV),file)
$(warning $(YELLOW)SDMMC_DEV not specified, defaulting to SD. Pass SDMMC_DEV=SD or SDMMC_DEV=EMMC to select explicitly.$(RESET))
endif
ifneq ($(SDMMC_DEV),SD)
ifneq ($(SDMMC_DEV),EMMC)
$(error $(RED)SDMMC_DEV must be SD or EMMC. Got '$(SDMMC_DEV)'$(RESET))
endif
endif

#SMP config
SMP ?= OFF

#HSMP config
HSMP ?= OFF

#Stack core count
CORE_COUNT ?= 4

#xSPI flash data lanes for AGILEX27: 1, 2, 4 or 8
XSPI_LANES ?= 1

#xSPI 8-lane protocol for AGILEX27: 118 (1S-1S-8S)
#888 (8S-8S-8S OPI) is not supported
XSPI_OCTAL ?= 118

#xSPI Auto Command submode for qspi_dma_sample: PIO or CDMA
XSPI_ACMD ?= PIO

#Common cmake configure arguments
CMAKE_ARGS := -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) -DCORE=$(CORE) -DSOC=$(SOC) -DCORE_COUNT=$(CORE_COUNT) -DSMP=$(SMP) -DHSMP=$(HSMP) -DPLATFORM=$(PLATFORM) -DSDMMC_DEV=$(SDMMC_DEV) -DXSPI_DATA_LANES=$(XSPI_LANES) -DXSPI_OCTAL_MODE=$(XSPI_OCTAL)

#demo path for hello world and demo applications
DEMO_PATH := FreeRTOS/Demo/SOCFPGA/apps
SAMPLES_PATH := samples/

##############################################################################
# Makefile starts here
##############################################################################

##############################################################################
# Makefile starts here
##############################################################################

# Default target executed when no arguments are given to make.
default_target: all
.PHONY : default_target

###############################################################################
#                          UTILITY TARGETS
###############################################################################
# Deep clean using git
.PHONY: dev-clean
dev-clean : clean
	git clean -dfx --exclude=/.vscode --exclude=.lfsconfig

# Using git
.PHONY: dev-update
dev-update :
	git pull
	git submodule update --init --recursive

# Prep workspace
venv:
	$(PYTHON3) -m venv $(VENV_DIR)
	$(VENV_PIP_INSTALL) --upgrade pip
	$(VENV_PIP_INSTALL) -r requirements.txt


.PHONY: venv-freeze
venv-freeze:
	$(VENV_PIP) freeze > requirements.txt
	sed -i -e 's/==/~=/g' requirements.txt

.PHONY: prepare-tools
prepare-tools : venv


###############################################################################
#                          Samples Targets
###############################################################################


hello_world:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(DEMO_PATH)/hello_world -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@
	@echo "hello world build completed Successfully.\nOutput Directory : build/$@"
.PHONY : hello_world


cli_app:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(DEMO_PATH)/samples/$@ -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "cli app build completed Successfully.\nOutput Directory : build/$@"
.PHONY : cli_app


main_full:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(DEMO_PATH)/samples/$@ -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "os tests build completed Successfully.\nOutput Directory : build/$@"
.PHONY : main_full


main_blinky:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(DEMO_PATH)/samples/$@ -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "blinky app build completed Successfully.\nOutput Directory : build/$@"
.PHONY : main_blinky


enet_demo:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(DEMO_PATH)/samples/main_freertosplus_basic -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@  -j${nproc}
	@echo "enet app build completed Successfully.\nOutput Directory : build/$@"
.PHONY : enet_demo

heterogeneous_multi_block_test:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(DEMO_PATH)/samples/heterogeneous_multi_block_test -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "heterogeneous_multi_block_test build completed Successfully.\nOutput Directory : build/$@"
.PHONY : heterogeneous_multi_block_test


samples: dma_sample bridge_sample fatfs_sample fpga_manager_sample gpio_sample i2c_sample i2c_temp_sample i3c_sample i3c_temp_sample iossm_sample qspi_sample sdmmc_sample reboot_manager_sample seu_sample spi_sample timer_sample uart_sample fcs_sample rsu_sample sdm_mailbox_sample usb3_sample wdt_sample multi_thread_sample ecc_sample usb_otg_sample
.PHONY : samples


dma_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/dma -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : dma_sample


ecc_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/ecc -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : ecc_sample


bridge_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/bridge -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : bridge_sample


fatfs_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/fatfs -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : fatfs_sample


fpga_manager_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/fpga_manager -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : fpga_manager_sample


gpio_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/gpio -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : gpio_sample


i2c_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/i2c -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : i2c_sample


i2c_temp_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/i2c -B build/$@ $(CMAKE_ARGS) -DI2C_TEMP_SAMPLE=ON
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : i2c_temp_sample


i3c_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/i3c -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : i3c_sample


i3c_temp_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/i3c -B build/$@ $(CMAKE_ARGS) -DI3C_TEMP_SAMPLE=ON
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : i3c_temp_sample


iossm_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/iossm -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : iossm_sample


qspi_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/qspi -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : qspi_sample

qspi_dma_sample:
	@if [ "$(SOC)" != "AGILEX27" ]; then echo "Error: $@ is only supported on AGILEX27 (SOC=$(SOC))"; exit 1; fi
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/qspi/qspi_dma -B build/$@ $(CMAKE_ARGS) -DXSPI_ACMD_MODE=$(XSPI_ACMD)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : qspi_dma_sample


reboot_manager_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/reboot_mngr -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : reboot_manager_sample


sdm_mailbox_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/sdm_mailbox -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : sdm_mailbox_sample


sdmmc_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/sdmmc -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : sdmmc_sample


seu_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/seu -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : seu_sample


spi_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/spi -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : spi_sample


timer_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/timer -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : timer_sample


uart_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/uart -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : uart_sample


fcs_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/fcs -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : fcs_sample

RSU_PFG := $(abspath $(SAMPLES_PATH)/rsu/$(RSU_TYPE)/initial_image.pfg)

rsu_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/rsu -B build/$@ $(CMAKE_ARGS) -DPFG_QSPI=$(RSU_PFG) -DRSU_TYPE=$(RSU_TYPE)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : rsu_sample


usb3_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/usb3 -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : usb3_sample


wdt_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/wdt -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : wdt_sample


multi_thread_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/multithread_samples -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed successfully.\nOutput directory: build/$@"
.PHONY : multi_thread_sample


usb_otg_sample:
	rm -rf build/$@
	@$(CMAKE_COMMAND) -S $(SAMPLES_PATH)/usb_otg -B build/$@ $(CMAKE_ARGS)
	@make -C build/$@ -j${nproc}
	@echo "$@ build completed Successfully.\nOutput Directory : build/$@"
.PHONY : usb_otg_sample

all: hello_world cli_app enet_demo main_full main_blinky samples

help:
	@echo "The following are some of the valid targets for this Makefile:"
	@echo "... all (the default if no target is provided)"
	@echo "... clean"
	@echo "... hello_world"
	@echo "... cli_app"
	@echo "... enet_demo"
	@echo "... heterogeneous_multi_block_test"
	@echo "... main_blinky"
	@echo "... main_full"
	@echo "... samples (builds all the sample applications)"
	@echo "... dma_sample"
	@echo "... bridge_sample"
	@echo "... ecc_sample"
	@echo "... fatfs_sample"
	@echo "... fpga_manager_sample"
	@echo "... gpio_sample"
	@echo "... i2c_sample"
	@echo "... i2c_temp_sample"
	@echo "... i3c_sample"
	@echo "... i3c_temp_sample"
	@echo "... iossm_sample"
	@echo "... qspi_sample"
	@echo "... qspi_dma_sample"
	@echo "... reboot_manager_sample"
	@echo "... sdm_mailbox_sample"
	@echo "... sdmmc_sample"
	@echo "... seu_sample"
	@echo "... spi_sample"
	@echo "... timer_sample"
	@echo "... uart_sample"
	@echo "... fcs_sample"
	@echo "... usb3_sample"
	@echo "... wdt_sample"
	@echo "... sdk_doc (build doxygen docs)"
	@echo "... naturaldocs (build Natural Docs HTML)"
	@echo "... usb_otg_sample"
	@echo "Note : Dont run make with multiple job at once."
.PHONY : help

clean:
	rm -rf build
	rm -rf $(DOXYGEN_PATH)
	rm -rf $(NATURALDOCS_OUT) $(NATURALDOCS_PROJECT)
	rm -rf RTOSApp.elf

sdk_doc:
	doxygen Doxyfile
	@echo "Doxygen build completed. Docs generated at : $(DOXYGEN_PATH)"

.PHONY: naturaldocs
naturaldocs:
	@test -f $(NATURALDOCS_BIN) || { echo "Natural Docs not found at $(NATURALDOCS_BIN)"; exit 1; }
	mkdir -p $(NATURALDOCS_PROJECT) $(NATURALDOCS_OUT)
	perl $(NATURALDOCS_BIN) \
	    $(foreach d,$(NATURALDOCS_SRC),-i $(d)) \
	    $(foreach x,$(NATURALDOCS_EXCLUDE),-xi $(x)) \
	    -o HTML $(NATURALDOCS_OUT) \
	    -p $(NATURALDOCS_PROJECT)
	@echo "Natural Docs build completed. Docs generated at: $(NATURALDOCS_OUT)"


-include not_shipped/Makefile.mk
