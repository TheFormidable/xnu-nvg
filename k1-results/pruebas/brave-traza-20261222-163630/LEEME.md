# brave-traza 22-dic 16:36 (reinicio19), Brave aislado en la página del proyecto, 0 Xid

| caso | gpu fps / p50 / max ms | sw (--disable-gpu) fps / p50 / max ms |
|---|---|---|
| reposo | 18.3 / 55.4 / 85.1 | 64.6 / 15.5 / 79.3 |
| desplazamiento | 15.4 / 60.7 / 271.3 | 72.5 / 11.5 / 36 |

Igual que el 22-dic a las 14:01 (16 y 14 fps). Traza D5b: 0 líneas. El proceso GPU de Brave («Brave Browser Helper
(Aperitif)», --type=gpu-process, con NVGMetal y libnvg_vulkan cargados) no registró nada de NVGMetal: con el sandbox no lee
/Users/Shared/xnu-nvg/env.txt, así que NVG_CB_TRACE no se le activó. Solo lo leyó el proceso principal, que deja el
dispositivo aparcado y no trabaja. Arreglado en brave-traza.sh: la traza le llega por open --env y sus líneas salen por
el stderr del proceso. Hay que repetir la medición.
