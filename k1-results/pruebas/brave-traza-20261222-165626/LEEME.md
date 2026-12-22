# brave-traza 22-dic 16:56 (reinicio19), pantalla encendida y ventana a la vista, 0 Xid

| caso | gpu fps / p50 / max ms | sw fps / p50 / max ms |
|---|---|---|
| reposo | 20.5 / 49 / 85 | 68.7 / 14.5 / 24 |
| desplazamiento | 18.4 / 51 / 92 | 75.5 / 11.3 / 26 |

Traza D5b (12288 command buffers, us p50/p90/p99): commit->submit 35/58/126; vkQueueSubmit2 18/40/1055;
submitted->seen done 223/609/3168; completion handlers 875/2370/7570; commit gap 2960/6853/21050.

Muestra de 8 s del proceso GPU (sample, desplazando; el fichero se queda en el Mac): el hilo principal no descansa
(2 de 4910 muestras en espera de mensajes). ~63 % dentro del driver NVIDIA haciendo llamadas al RM:
- alloc de RM event (clase 0x5, índice 0x38000023 en el subdevice): 1168 muestras (24 %); su free, en otro hilo, 974;
- espera de un mutex de libnvg_abi: 900 (18 %);
- nvg_present_commit en cada commit: k_refresh (surface refresh por IOKit) 734 y k_state 364 (~22 %);
- open del control: 271.
Por command buffer el driver hace (stderr, ~12.5k de cada en la pasada gpu): heap kind=4 de 1.25 MiB alloc y free,
sparse map y unmap, y RM event alloc y free. nvg_queue reutiliza cada command buffer con vkResetCommandBuffer.
Cambio (sin instalar): reiniciar el pool entero (vkResetCommandPool, 0), como aconseja NVIDIA, para que el driver
conserve esa memoria. Falta medir si quita la rotación; si no, siguiente: el refresh de superficie en cada commit.
