# Reconexión de HDMI (22-dic 00:02, reinicio16 sin NMHDA), solo lectura

- 00:02:15 desconexión, 00:02:22 reconexión: hotplug ok, modeset 1920x1080@99,65 (flipResult 0), flips y vblanks siguen.
- WindowServer (pid 159) vivo desde el arranque, sin .ips ni pánico; la captura de 00:04 muestra el escritorio normal.
- Durante la reconfiguración WS mandó una tabla gamma toda negra; NVGFB la ignoró (conserva la anterior).
- La captura es de lo compuesto, no de lo que sale por el cable: si el monitor está negro, el fallo está en el enlace.
