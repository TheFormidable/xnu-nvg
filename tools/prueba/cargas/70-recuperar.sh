#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 240
# the device rebuilt as after a GPU fault, with no fault (the real fault needs a person: tools/pruebas/recuperacion*.sh)
. "$(dirname "$0")/comun"
metal recover --frames 900 --lose-at 120
