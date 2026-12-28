# BORRADOR: permiso adicional para los componentes de NVIDIA

**En revisión. NO concedido. No se aplica a ningún fichero ni se cita en las cabeceras.**
Identificador previsto (SPDX 3.0): `GPL-3.0-only WITH AdditionRef-nvg-nvidia`.

Permisos adicionales bajo la sección 7 de la GNU GPL versión 3, sobre los ficheros de xnu-nvg cuyo copyright es de quien
los concede. No alcanzan a material de terceros (categoría C de `docs/PROCEDENCIA.md`).

**A. Bibliotecas propietarias.** Se permite enlazar, cargar por dlopen (o con un cargador propio) y ejecutar en el mismo
proceso las bibliotecas cerradas enumeradas al final, y distribuir el binario combinado con las condiciones 1 a 4.

**B. Firmware.** Se permite que este programa solicite, cargue y haga usar al GSP el firmware propietario del
dispositivo, sin que el firmware pase a considerarse parte de esta obra ni quede cubierto por la GPLv3.

Condiciones (solo para A):
1. Las partes bajo GPLv3 siguen bajo GPLv3; la excepción no las relicencia.
2. Se entrega la Fuente Correspondiente de esas partes bajo GPLv3.
3. Las bibliotecas y el firmware de NVIDIA no pasan a GPLv3.
4. La excepción sigue a los ficheros que la llevaban, salvo retirada expresa.

No concede derechos sobre nada de NVIDIA: su uso se rige por la licencia de NVIDIA. Los componentes que NVIDIA publica
como fuente bajo MIT no lo necesitan.

Bibliotecas: el controlador de NVIDIA 620.85.02 para Linux x86_64: ICD Vulkan y EGL (`libEGL_nvidia`,
`libnvidia-eglcore`, `libnvidia-glcore`, `libnvidia-glsi`, `libnvidia-vulkan-producer`), compiladores
(`libnvidia-glvkspirv`, `libnvidia-gpucomp`, `libnvidia-ptxjitcompiler`), `libcuda` y `libnvidia-ml`, `libnvoptix`,
`libnvidia-rtcore`, `libnvidia-present`, NGX (`libnvidia-ngx*`), y las que esas carguen del mismo paquete;
las bibliotecas DLSS 310.9.16 (`libnvidia-ngx-dlss`, `dlssd`, `dlssg`) y el SDK NGX (`libnvsdk_ngx.a`, enlazado de forma
estática en `native/ngx`), bajo la licencia de los SDK RTX de NVIDIA.
