#!/bin/bash
# s148/sbx2a.sh [TAG] : cuInit WITHOUT the guest SANDBOX_RUNTIME default (Isaac's authorization, 2026-12-04), so libcuda
# mounts its cuda-uvmfd server on the framed SOCK_SEQPACKET emulation (guest_events.c). Same guard as every UVM run:
# s148/uvm-exp-check.sh (test boot only, WindowServer and 30 NVRM counters before/after). Nothing else differs.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
export NVG_SANDBOX_RUNTIME_DEFAULT=0 NVG_PROBE_PHASES=4
exec bash "$X/s148/uvm-exp-check.sh" "${1:-sbx2a}"
