#!/bin/bash
# ps-fence build (a183e44e, air.atomic.fence) against the loaded RM's driver (620.85.02)
cd ~/xnu-nvg-work/cuda; unset NVG_DRIVER_VERSION; S=/private/tmp/claude-501/s/710648400325/scratchpad
bash native/build_inproc.sh > $S/psf-inproc.txt 2>&1; rc=$?; echo inproc rc=$rc; [ $rc = 0 ] || exit 1; git rev-parse HEAD > build/.inproc-commit
for f in research/nvvm_graphics/air2nvvm/air2nvvm.cpp research/nvvm_graphics/air2nvvm/air2nvvm_api.h; do [ $f -nt build/libair2nvvm.a ] && { research/nvvm_graphics/air2nvvm/build_macos.sh > $S/psf-air.txt 2>&1; echo air rc=$?; break; }; done
metal/frontal/build_macos.sh build/ps-fence > $S/psf-metal.txt 2>&1; echo metal rc=$?; tail -1 $S/psf-metal.txt | cut -c1-140
