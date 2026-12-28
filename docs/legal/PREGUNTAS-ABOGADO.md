# Preguntas para el abogado (España y UE)

**Proyecto:** xnu-nvg, controlador para usar tarjetas NVIDIA en macOS (Intel). Código propio en GPL-3.0-only; parte
copiada de un controlador ajeno también GPL-3.0-only (lista en `docs/PROCEDENCIA.md`). Carga en el proceso bibliotecas
cerradas de NVIDIA que el usuario saca del `.run` oficial de Linux; ni el repositorio ni el paquete las llevan. Los
kexts se compilan de los módulos abiertos de NVIDIA (MIT/GPL-2.0). Pedimos respuestas **por escrito y fechadas**.

1. ¿Cargar ELF propietarios en el mismo proceso (dlopen o cargador propio, con nuestra capa dando los símbolos que
   piden) crea una obra derivada a efectos de la GPLv3, o es agregación?
2. ¿Es válida y oponible la excepción de `LICENSES/EXCEPCION-NVIDIA.md` (permisos A y B, condiciones 1-4)? ¿Hace falta
   el permiso B para el firmware, que es dato y no código enlazado?
3. El paquete no lleva nada de NVIDIA y el usuario lo saca del `.run`. ¿Cómo queda eso frente a las cláusulas 1.1, 2.2
   y 2.3 de la licencia de NVIDIA?
4. El instalador crea en el Mac del usuario un Mach-O firmado que contiene cada ELF byte a byte
   (`nvgmetal_elfsign.sh`). ¿Firmarlo o envolverlo así es modificarlo o crear una obra derivada (cláusula 2.3)?
5. ¿Extraer los ficheros sin descompilar cae en la cláusula de ingeniería inversa (2.2)?
6. Para interoperar hemos observado lo que produce el compilador de NVIDIA y leído símbolos y reubicaciones de sus
   bibliotecas (tablas `*-layout*.txt` y manifiestos que sí viajan en el paquete). ¿Lo ampara la interoperabilidad
   (Directiva 2009/24/CE, arts. 5.3 y 6; LPI art. 100) frente a la cláusula 2.2?
7. Publicamos el binario con ficheros derivados del proyecto ajeno (categoría C), que la excepción no cubre, junto a
   los nuestros, y carga las bibliotecas de NVIDIA. ¿Podemos distribuirlo así?
8. La GPLv3 concede patentes en su §11, prohíbe demandar por ellas en el §10 y revoca en el §8. ¿Nos protege o nos
   expone si un tercero aporta patentes?
9. CLA (`CLA.md`): ¿basta una licencia amplia, sin cesión, para poder vender licencias comerciales?
10. ¿Hasta dónde llega el uso nominativo de «NVIDIA» y «macOS» en web, README y nombre?
11. ¿Qué valor probatorio tienen el historial de git y el registro de la obra?
12. La reescritura la hace un modelo de IA que no abre el código copiado, pero no se puede demostrar que no lo viera al
    entrenarse. ¿Qué valor tiene eso como sala limpia? ¿Es del autor humano el copyright del código generado con IA?
    (Casi todo el proyecto se escribió así.)
13. `native/ngx` (nuestro, GPL-3.0-only) enlaza de forma estática `libnvsdk_ngx.a` del DLSS SDK. Su licencia (4.e) prohíbe
    usarlo de modo que quede sujeto a una licencia libre. ¿Podemos distribuir ese binario con la excepción del §7, o hay
    que dar a ese módulo otra licencia o compilarlo siempre en el equipo del usuario?
14. El paquete lleva `VoodooHDA.kext` (BSD, con IOAudioFamily de Apple bajo APSL, incompatible con la GPL) como programa
    aparte que no enlaza con el nuestro. ¿Es mera agregación? ¿Basta con señalar el commit público como fuente (APSL 2.0
    §2.3) o debemos alojar una copia nuestra?
15. El instalador baja en el equipo del usuario, de las fuentes oficiales, el driver, DLSS, CUDA y cuDNN de NVIDIA. ¿Basta
    una sola pantalla con los enlaces a sus licencias y un «sí» antes de descargar? ¿Hay problema en usar en macOS las
    bibliotecas para Linux (la EULA de CUDA, 2.3, habla de Linux, FreeBSD y derivados al permitir copiarlas)?
