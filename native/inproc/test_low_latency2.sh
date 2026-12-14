#!/bin/sh
# Device-side VK_NV_low_latency2 dispatch smoke test. Does not build anything.
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo "usage: $0 /path/to/test_inproc_icd [path/to/libnvg_vulkan.dylib]" >&2
    exit 2
fi

probe=$1
lib=${2:-build/libnvg_vulkan.dylib}
out=${TMPDIR:-/tmp}/nvg-low-latency2.$$

cleanup() { rm -f "$out"; }
trap cleanup EXIT HUP INT TERM

if [ ! -x "$probe" ]; then
    echo "FAIL: probe is not executable: $probe" >&2
    exit 2
fi
if [ ! -r "$lib" ]; then
    echo "FAIL: ICD library is not readable: $lib" >&2
    exit 2
fi

if ! NVG_TEST_EXTS=VK_NV_low_latency2 "$probe" "$lib" 1 >"$out" 2>&1; then
    cat "$out"
    echo "FAIL: in-process proprietary ICD smoke test failed" >&2
    exit 1
fi
cat "$out"

awk -F= '$1 == "VK_NV_low_latency2_spec_version" && $2 >= 3 { ok=1 } END { exit !ok }' "$out" || {
    echo "FAIL: VK_NV_low_latency2 revision 3 or newer was not advertised" >&2
    exit 1
}

for command in \
    vkGetLatencyTimingsNV \
    vkLatencySleepNV \
    vkQueueNotifyOutOfBandNV \
    vkSetLatencyMarkerNV \
    vkSetLatencySleepModeNV
do
    grep -Fq "LOW_LATENCY2_ENTRY $command RESOLVED_VENDOR " "$out" || {
        echo "FAIL: $command did not resolve into the NVIDIA vendor closure" >&2
        exit 1
    }
done

echo "VK_NV_low_latency2 ABI/provenance smoke: PASS"
echo "NOTE: this does not exercise sleep signaling, frame markers, timing reports, or real swapchain pacing."
