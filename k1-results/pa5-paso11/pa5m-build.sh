#!/bin/bash
# PA5 paso 11 build against the loaded RM's driver (620.85.02)
cd ~/xnu-nvg-work/cuda; unset NVG_DRIVER_VERSION; S=/private/tmp/claude-501/s/710648400325/scratchpad
bash native/build_inproc.sh > $S/pa5m-inproc.txt 2>&1; rc=$?; echo inproc rc=$rc; [ $rc = 0 ] || exit 1; git rev-parse HEAD > build/.inproc-commit
for f in research/nvvm_graphics/air2nvvm/air2nvvm.cpp research/nvvm_graphics/air2nvvm/air2nvvm_api.h; do [ $f -nt build/libair2nvvm.a ] && { research/nvvm_graphics/air2nvvm/build_macos.sh > $S/pa5m-air.txt 2>&1; echo air rc=$?; break; }; done
metal/frontal/build_macos.sh build/pa5m > $S/pa5m-metal.txt 2>&1; echo metal rc=$?; tail -1 $S/pa5m-metal.txt | cut -c1-140
tools/medicion/compilar.sh $PWD/build/pa5m-med 2>&1 | tail -1
