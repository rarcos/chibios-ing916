# Copyright (C) 2026 Ricardo Arcos
# SPDX-License-Identifier: Apache-2.0
# ChibiOS HAL port for INGCHIPS ING916.
#
# Needs:
#   CHIBIOS          ChibiOS tree
#   ING916_PORT      root of this port
#   INGCHIPS_SDK     ING918XX_SDK_SOURCE checkout (pinned, see tools/fetch_deps.sh)
#
# The port uses the SDK's register definitions (ingsoc.h) and a few of its
# FWlib drivers (Apache-2.0) for clock gating and pin control, and its flash
# routines (BSP/eflash.c, which call the chip's mask ROM).

ING916_HAL := $(ING916_PORT)/os/hal/ports/INGCHIPS/ING916

PLATFORMSRC_ING916 := $(ING916_HAL)/hal_lld.c \
                      $(ING916_HAL)/ing916_irq.c \
                      $(ING916_HAL)/hal_st_lld.c \
                      $(ING916_HAL)/hal_pal_lld.c \
                      $(ING916_HAL)/hal_usb_lld.c \
                      $(ING916_HAL)/hal_efl_lld.c \
                      $(INGCHIPS_SDK)/src/FWlib/peripheral_sysctrl.c \
                      $(INGCHIPS_SDK)/src/FWlib/peripheral_pinctrl.c \
                      $(INGCHIPS_SDK)/src/FWlib/peripheral_gpio.c \
                      $(INGCHIPS_SDK)/src/BSP/eflash.c

PLATFORMINC_ING916 := $(CHIBIOS)/os/hal/ports/common/ARMCMx \
                      $(ING916_HAL) \
                      $(INGCHIPS_SDK)/src/FWlib \
                      $(INGCHIPS_SDK)/src/BSP \
                      $(INGCHIPS_SDK)/src/Tools \
                      $(INGCHIPS_SDK)/bundles/noos_mini/inc

# The platform API headers check for these.
PLATFORMDEFS_ING916 := -DUSE_STDPERIPH_DRIVER

# Shared variables
ALLCSRC += $(PLATFORMSRC_ING916)
ALLINC  += $(PLATFORMINC_ING916)
