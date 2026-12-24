#!/bin/sh
# C-161: the VRAM the firmware console occupies (vtFbBaseAddress/vtFbSize) stays reserved by the RM for the whole boot.
# framebufferConsoleDisabled (NVKMS: NV0076_CTRL_CMD_NOTIFY_CONSOLE_DISABLED) gives it back to the RM heap, which then
# hands it to the next allocation -- a scanout or a WindowServer surface -- while the platform console (boot progress,
# IOFramebuffer's console on wake, a panic screen) can still write through its old address: black screen with only the
# cursor. NVIDIA's own nvidia-drm only calls it when its fbdev replaces the firmware console, which this driver never does.
# usage: check_console_reserve.sh
X=$(cd "$(dirname "$0")/.." && pwd)
if grep -nE '\bframebufferConsoleDisabled[[:space:]]*\(' "$X/src/"*.c "$X/src/"*.cpp "$X/src/"*.inc; then
    echo "console reserve: FAILED (the firmware console's VRAM is given back to the RM)"; exit 1
fi
echo "console reserve: OK (firmware console VRAM kept reserved)"
