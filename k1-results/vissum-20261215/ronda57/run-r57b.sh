#!/bin/bash
# intento 2: cabeceras Vulkan del repo (vendor-local), como metal/frontal/build_macos.sh
export VULKAN_INCLUDE=$HOME/xnu-nvg-work/wt-vissum/vendor-local/Vulkan-Headers/include
exec bash "$(dirname "$0")/run-r57.sh"
