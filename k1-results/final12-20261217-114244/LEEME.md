# final12 (17-dic, 11:43): modo normal, bundle sin instalar

Compilado sobre HEAD cd45ad3a (incluye 3291272). Receta de reinicio2:
- NVGMetal, más NVGGL recompilado en HEAD (con nvggl_publish), más VT de reinicio2. Sin kexts.
La tanda corrió bajo .gpu-lock sobre el bundle SIN firmar (frontal c67bf299…), con 40-air, 46, 60-gl y 50-mtl-sondas.
Resultado: PASS 52, FAIL 0, SKIP 3.
Después lo firmé con B2 (55 twins) y NVGMETAL_CHECK volvió a dar PASS. Frontal firmado: f8867fc4f05664d295f039ccab1390007b4acb4a53edf42c7bb787885b1bbf4f
