#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# limite: 120
. "$(dirname "$0")/comun"
falta "$ICD"; falta "$P/vkapps_probe"
exec "$P/vkapps_probe" "$ICD" 120
