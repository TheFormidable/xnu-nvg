#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# actualizar.sh [KEXT]: a newer build of one of our kexts (default NVGAccelerator) on trial on macOS 27 with Anathema,
# in a start with xnvg=1, from the newest lite package in Downloads. The same as siguiente.sh KEXT.
exec sh "$(dirname "$0")/siguiente.sh" "${1:-NVGAccelerator}"
