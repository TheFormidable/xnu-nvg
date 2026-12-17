#!/bin/bash
echo "== $(date +%T)"
kextstat 2>/dev/null | grep -E "NVGAccelerator|NVGFramebuffer" | awk '{print $6,$7}'
ioreg -lw0 -r -c NVGFramebuffer | grep -o -E '"gamma-(commits|fails)"=[0-9]+' | sort -u
ioreg -lw0 -r -c NVGAccelerator -k nvga-present | grep -o '"gamma-pipe-[a-z]*"=[0-9a-fx]*' | sort -u
ioreg -lw0 -r -c NVGADeviceControl | grep -E '"nvga-agdc-(calls|last-refused)"' | sed 's/^[ |]*//'
