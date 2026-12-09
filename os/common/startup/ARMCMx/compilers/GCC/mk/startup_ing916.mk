# Copyright (C) 2026 Ricardo Arcos
# SPDX-License-Identifier: Apache-2.0
# ChibiOS startup files for an app on top of the INGCHIPS ING916 platform.
#
# Needs:
#   CHIBIOS          ChibiOS tree
#   ING916_PORT      root of this port
#   INGCHIPS_SDK     INGCHIPS SDK files (default: the copy in os/common/ext)

INGCHIPS_SDK ?= $(ING916_PORT)/os/common/ext/INGCHIPS

STARTUPSRC = $(CHIBIOS)/os/common/startup/ARMCMx/compilers/GCC/crt1.c

STARTUPASM = $(ING916_PORT)/os/common/startup/ARMCMx/compilers/GCC/crt0_ing916.S

STARTUPINC = $(CHIBIOS)/os/common/portability/GCC \
             $(CHIBIOS)/os/common/startup/ARMCMx/compilers/GCC \
             $(ING916_PORT)/os/common/startup/ARMCMx/devices/ING916 \
             $(CHIBIOS)/os/common/ext/ARM/CMSIS/Core/Include \
             $(INGCHIPS_SDK)/src/StartUP/ing916 \
             $(INGCHIPS_SDK)/src

# The ChibiOS rules_*.ld files live here; the device script lives in the port.
STARTUPLD  = $(CHIBIOS)/os/common/startup/ARMCMx/compilers/GCC/ld
STARTUPLD_ING916 = $(ING916_PORT)/os/common/startup/ARMCMx/compilers/GCC/ld

# Shared variables
ALLXASMSRC += $(STARTUPASM)
ALLCSRC    += $(STARTUPSRC)
ALLINC     += $(STARTUPINC)
