#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Shows the probe window for ~10 s on NVIDIA's GL (after dev_setup.sh this boot): an orange triangle on blue is right.
H=$(cd "$(dirname "$0")" && pwd)
A=$H/build/abi-dev
if [ -f "$A/libnvg_abi.dylib" ]; then DYLD_LIBRARY_PATH=$A "$H/build/gld_spy_probe" 600 2>/dev/null; else "$H/build/gld_spy_probe" 600 2>/dev/null; fi | grep -E 'renderer=|PASS|FAIL'
