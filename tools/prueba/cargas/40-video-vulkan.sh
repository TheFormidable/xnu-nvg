#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 600
# Vulkan Video decode of the corpus clips, every frame against its md5
. "$(dirname "$0")/comun"
falta "$P/nvgvideo_gpu"
K=$(dirname "$0")/../../../metal/video/gpu/corpus; falta "$K"
exec "$P/nvgvideo_gpu" "$K"/*.264 "$K"/*.265 "$K"/*.ivf
