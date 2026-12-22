# candidato19: bundle sin instalar, probado sobre reinicio18 instalado (22-dic)

- Compilado desde 37b9583d (lleva 5ec466f7, 1e3c308d y eb9b430e) con `XNVG_SIN_PAQUETE=1 tools/compilar.sh candidato19`: COMPILAR PASS.
- Hashes: NVGA 3b70d690 (igual que reinicio18), NVGMetal 3f8bcdeb, libnvg_abi 95404073, NVGGL e5372ed0. No es el paquete final de reinicio.
- 0 Xid en todas las pruebas. Cerrojo de GPU tomado prueba a prueba; caché de pipelines apartada en cada una.

## Pruebas cortas (pruebas-1409/, rc.txt)
El candidato se carga sin instalar: devhook.dylib con NVG_BUNDLE, o el bundle como argumento en iq3_tab.

| Prueba | Instalado (reinicio18) | Candidato19 |
|---|---|---|
| parallel_ds | PARALLEL_DS FAIL | PARALLEL_DS PASS |
| iq3_tab (eb9b430e) | IQ3_TAB FAIL (deq: 13769 de 16384 mal) | IQ3_TAB PASS (0 de 288 en la tabla, 0 de 16384 en deq) |
| gemv_parity | 51 FAIL / 66 PASS | 51 FAIL / 66 PASS |

En gemv_parity fallan los mismos casos en los dos: F32 3, IQ3_S 6, IQ3_XXS 6, IQ4_NL 9, IQ4_XS 6, Q2_0 3, Q3_K 6, Q4_K 6, Q6_K 6. Solo cambia el kernel señalado en dos líneas IQ4_NL. El arreglo de la tabla IQ3 no corrige estos fallos de gemv a O2.

## Sondas (k1-results/sondas-20261222-141521)
`tools/tanda_final.sh sondas build/candidato19 build/independent/metal`: 53 PASS, 0 FAIL, 0 SKIP. M27 pasa esta vez.

## Sin correr
- La tanda CUDA (tools/tanda/run.sh OUT 70): el coordinador la retuvo mientras Isaac hace pruebas a mano.
