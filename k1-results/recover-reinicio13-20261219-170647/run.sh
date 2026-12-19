#!/bin/zsh
# sonda sin NVG_RECOVER: rebuild_core_probe sin su setenv, require_vendor 0x10de (como NVGMetal); el bundle instalado aplica env.txt
set -u
R=~/xnu-nvg-work/wt-recover13; O=~/xnu-nvg-work/medicion/recover13; VK=~/xnu-nvg-work/vkapp/prefix/include
if [ ! -x $O/recover_default_probe ]; then
  sed -e 's/^    setenv("NVG_RECOVER", "1", 1);$/    \/\* sin setenv: modo por defecto \*\//' \
      -e 's/struct nvg_device_info info = { gipa, 0, 0, "rebuild-core-probe"/struct nvg_device_info info = { gipa, 0x10de, 0, "recover-default-probe"/' \
      $R/metal/core/tools/rebuild_core_probe.c > $O/recover_default_probe.c
  cd $R && cc -arch x86_64 -std=gnu11 -O1 -I $VK -I include -I metal/core $O/recover_default_probe.c \
    metal/core/nvg_device.c metal/core/nvg_queue.c metal/core/nvg_exec.c metal/core/nvg_rules.c metal/core/nvg_sparse.c \
    metal/core/nvg_texture.c metal/core/nvg_texture_blit.c metal/core/nvg_texture_fmt.c metal/core/nvg_sampler.c \
    metal/core/nvg_heap.c metal/core/nvg_args.c -o $O/recover_default_probe 2>$O/build.log || { echo BUILD FAIL; tail $O/build.log; exit 1; }
fi
echo "env NVG_RECOVER: ${NVG_RECOVER-<unset>}"; echo "env.txt: $(tr '\n' ' ' < /Users/Shared/xnu-nvg/env.txt)"
/usr/bin/env -u NVG_RECOVER -u NVG_RECOVER_TEST $O/recover_default_probe
