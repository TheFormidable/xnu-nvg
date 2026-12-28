# HDR en 26.7.5, cand2 con nvgfbhdr=1 (28-dic, solo lectura)
## Medido
- hdr.sh ver: HDR encendido (SLSDisplaySupportsHDRMode=1, activo). CoreDisplay: soporta 1, activo 1; color space ITUR_2020; override hdr-policy=01 leído.
- Kernel 15:46:19: "rotated timing 0x1001 on raster mode 1 -> 0x0" (la etiqueta sale para cualquier id propio): macOS puso el gemelo HDR10 0x1001;
  con ese id el kext llama hdrFromMode(true) (nvgfb_modes.inc:455-459). No hay modo posterior. CG informa 0x2 (modo base).
- GetPotentialHeadroom = 1.000, Current 1.000, Reference 0.000.
## Desensamblado (CoreDisplay 26.7.5)
- PotentialHeadroom() devuelve el campo +0x23c (si +0x60->0x10==1; si no, constante).
- +0x23c lo escribe solo PropertyChanged() (movups a +0x230), con el cálculo HRCalc en línea (PropertyChanged-26.7.5.txt).
- IsHDR10() exige conexión+0x14c==1 y modo de tubería +0x2b0==4.
## No determinado
Qué entrada de HRCalc hace que el margen quede en 1,0 (CGXIsHDRSupported, HDR10MetaData, modo de salida, claves display-*-luminance-limit).
No es observable desde otro proceso (WindowServer, SIP); falta seguir el flujo de HRCalc instrucción a instrucción.
No comprobado si el monitor muestra HDR en este arranque.
