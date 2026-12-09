#!/bin/sh
# Copyright (C) 2026 Ricardo Arcos
# SPDX-License-Identifier: Apache-2.0
# Fetch the external sources this port builds against, at pinned commits.
#
#   ext/ING918XX_SDK_SOURCE  INGCHIPS SDK. Pinned to the commit whose noos_mini
#                            ING9168xx bundle (v2.3.39) matches the platform
#                            binary on the GMK68 / P75 (see ../decompiled/README.md).
#   ext/qmk_firmware         QMK, with the ChibiOS and ChibiOS-Contrib it pins.
set -eu

here=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$here/ext"
cd "$here/ext"

SDK_COMMIT=103baa7d
QMK_COMMIT=261e936c14c7b732a2fd6c9bd2a5ac4f405a987f

if [ ! -d ING918XX_SDK_SOURCE ]; then
    git clone --filter=blob:none https://github.com/ingchips/ING918XX_SDK_SOURCE.git
fi
git -C ING918XX_SDK_SOURCE checkout -q "$SDK_COMMIT"

if [ ! -d qmk_firmware ]; then
    git clone --filter=blob:none https://github.com/qmk/qmk_firmware.git
fi
git -C qmk_firmware checkout -q "$QMK_COMMIT"
git -C qmk_firmware submodule update --init --depth 1 lib/chibios lib/chibios-contrib

echo "ext/ ready"
