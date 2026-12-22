# reinicio16c: reinicio16 + SOLO el arreglo de los rectángulos negros (22-dic, sin instalar)

## Si algo sale mal (también arrancando desde el disco): vuelta atrás

```sh
cd ~/xnu-nvg-work/wt-diario && sudo metal/install/nvgmetal_install.sh install build/final52/nvgmetal/NVGMetal.bundle && sudo shutdown -r now
```

Vuelve a poner el NVGMetal de hoy (0566466b, libnvg_abi 9a7d6c6d). No toca la USB ni los kexts. Probado en una raíz de
prueba (NVGMETAL_INSTALL_TEST_ROOT): instalar 16c y volver deja los dos ficheros idénticos a hoy.

## Instalar y reiniciar (un solo comando; reinicia solo si todo sale bien)

```sh
cd ~/xnu-nvg-work/wt-diario && sudo metal/install/nvgmetal_install.sh install build/reinicio16c/nvgmetal/NVGMetal.bundle && shasum -a 256 /Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_abi.dylib | grep -q '^d881401c' && echo "LIBNVG_ABI OK (arreglo vfd)" && sudo shutdown -r now
```

Arranca la USB como siempre (F12). La USB no cambia: sigue reinicio16b (sin NMHDA).

## Qué cambia

Solo el bundle NVGMetal (que lleva libnvg_abi.dylib, el runtime que usan Metal, NVGGL, NVGVideo y las apps Vulkan).
Código: e6d53bec (lo instalado hoy) + cherry-pick de a37e2c32 (vfd: un bind disperso que RM rechaza por páginas de
2 MiB se repite con páginas de 64 KiB), nada más. Kexts, USB, NVGGL y NVGVideo se quedan como reinicio16.

| fichero | hoy | reinicio16c |
|---|---|---|
| NVGMetal (frontal, firmado B2) | 0566466b | 7479f4c9 (sin firmar d2f49186) |
| libnvg_abi.dylib | 9a7d6c6d | d881401c (mismo código que el validado por el hilo de Metal, 35118c8c antes de empaquetar) |

check_paquete PASS; test_abi_runtime 0 FAIL.

## Pruebas en GPU sin instalar (cerrojo, reinicio16c-pruebas-20261222-0036)

- nvgmetal_iosurf2m (64 texturas IOSurface 1080p): PASS 0 de 64 malas, dos veces.
- 36-acc-import, 37-acc-pitch, 45-mtl-ws, 50-mtl-sondas: 21 PASS, 0 FAIL, 0 SKIP.
- 0 Xid y 0 "RM_MAP_MEMORY_DMA refused" durante las pruebas.
