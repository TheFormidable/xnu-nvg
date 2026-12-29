#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Rama de prueba: antes, metal/frontal/build_macos.sh ~/xnu-nvg-work/medicion/vram/prio/build ; luego prio_matriz.sh <<< "nombre VPRIO FPRIO FGATE LOW"
# variantes: VPRIO FPRIO FGATE LOW ('-' = sin poner). Para al primer fallo.
O=$HOME/xnu-nvg-work/medicion/vram/prio; export NVG_TEST_BUNDLE=$O/build/NVGMetal.bundle
cd $HOME/xnu-nvg-work/wt-vram
while read -r name vp fp fg low; do
  for k in VPRIO:$vp FPRIO:$fp FGATE:$fg LOW:$low; do v=MTL_PRESION_${k%%:*}; if [ "${k#*:}" = - ]; then unset $v; else export $v=${k#*:}; fi; done
  while [ -d $HOME/xnu-nvg-work/.gpu-lock ]; do sleep 5; done
  echo "== $name"; tools/vram/presion.sh $O/$name > $O/$name.log 2>&1; rc=$?
  grep -E 'SAMPLE (victim|lowered|step(5|1[05]|2[0-9])|extra|held|freed)|LOWED|FILLED|back|VERIFY after|STOP|ERR|RESULT|HOLD round=1 ' $O/$name.log
  [ $rc = 0 ] || { echo "PARADO en $name rc=$rc"; exit $rc; }
  sleep 3
done
