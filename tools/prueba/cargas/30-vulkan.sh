#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 120
. "$(dirname "$0")/comun"
falta "$ICD"; falta "$P/vkapps_probe"
exec "$P/vkapps_probe" "$ICD" 120
