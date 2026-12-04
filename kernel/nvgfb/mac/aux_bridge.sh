#!/bin/bash
# Kept for the F1 instructions already sent: same as aux_nvgfb.sh (which also handles the target build).
exec "$(cd "$(dirname "$0")" && pwd)/aux_nvgfb.sh" "$@"
