# Pestañas Brave, reinicio15 (620.85.02), 2026-12-21

pestanas.sh 10 8 3, perfil aislado en /tmp (vacío en cada pasada). Datos crudos: ~/xnu-nvg-work/k1-results/pestanas-20261221-183902.

| | gpu | sw |
|---|---|---|
| Ráfaga FCP p50 / p90 | 534 / 534 ms | 414 / 414 ms (+29 %) |
| SEQ, CPU del proceso GPU | 3,4 s | 0,2 s |
| Ráfaga, CPU del proceso GPU | 1,1 s | 0,1 s |
| SEQ rAF >50 ms / máx. | 4 / 407 ms | 0 / 42 ms |
| Ráfaga rAF >50 ms / máx. | 1 / 183 ms | 0 / 12,5 ms |

Xid: 0 reales (las 6-7 «xid» del log son de apfs tx_flush).

## Dónde se va el tiempo
Durante la ráfaga el proceso GPU está casi parado: la muestra sale en esperas. El coste está en la fase SEQ, cuando el proceso GPU arranca. La muestra extra (seq-extra.sample-gpu.txt) dice:
- Hilo principal: `-[NVGMTLDevice newRenderPipelineStateWithDescriptor:]` → make_render → build_render → nvg_shader_render_plan → nvg_shader_stage_nvuc → nvg_s3_compile_info, con unas 640 muestras de 4 s.
- 344 de esas muestras esperan un mutex dentro de nvg_s3_compile_info, que serializa las compilaciones.
- Los hilos ThreadPoolForegroundWorker de Dawn/Graphite compilan a la vez: air2nvvm_translate, LLVM PassManager y nvg_s3_compile_info.
- El proceso GPU de Brave (Helper «Aperitif») no deja ningún log de NVGMetal, porque el sandbox lo oculta. Nunca aparece «pipeline recipes»: no carga recetas.
- La caché de Brave nunca se llena: recipes.nvgrc data de las 15:31 (150 KB) y la carpeta e6af52… del pipeline cache sigue vacía («0 KiB»).

## Hipótesis
Cada proceso GPU de Brave compila desde cero, en primer plano, todas las pipelines de Dawn/Graphite (AIR→NVVM→S3), con un candado global de compilación que también bloquea al hilo principal. La caché de pipelines y recetas no persiste desde el Helper con sandbox. Dawn espera que Metal devuelva enseguida una pipeline ya cacheada.

## Recetas (bench_pipelines 32 16)
- Antes: bench_pipelines/recipes.nvgrc de 10,6 MB → «pipeline recipes …: 0», es decir, no cargó ninguna. 17,9 ms por pipeline uno a uno y 11,65 ms a la vez.
- Con la carpeta renombrada a bench_pipelines.bak-recetas: 19,0 / 13,4 ms; luego 17,0 / 12,0 ms, con «135 of 135 ready in 342 ms».
- El diario crece: 683 KB tras una sola pasada.
- No se confirma la hipótesis 50→20 ms: ya estaba en unos 18 ms y el archivo grande ni se cargaba.

## A/B sin sandbox (18:49, bundle instalado sin 96af858f; perfil /tmp; datos en ~/xnu-nvg-work/k1-results/pestanas-20261221-184905)
Con --disable-gpu-sandbox, NVGMetal escribe la caché en pipelines/com.brave.Browser.helper: 1 MB de pipelines y un recipes.nvgrc de 806 KB. A partir de la segunda pasada carga 97 recetas. La carpeta com.brave.Browser no cambia (0 KiB): el Helper usa su propio id.

| 3 pasadas | A (normal) | B (sin sandbox, tras calentar) |
|---|---|---|
| SEQ, CPU del proceso GPU | 3,3 s | 1,6 s |
| SEQ rAF >50 ms / máx. | 3 / 387 ms | 3 / 150 ms |
| Ráfaga FCP p50 = p90 | 456 ms | 550 ms |
| Ráfaga, CPU del proceso GPU | 1,0 s | 1,1 s |
| Ráfaga rAF >50 ms / máx. | 2 / 153 ms | 2 / 153 ms |

La caché reduce a la mitad la compilación del arranque y los saltos de rAF más largos. El FCP de la ráfaga no mejora: con 1 dato por pasada hay mucho ruido, y sin GPU daba 414 ms. Lo que queda en la ráfaga no es la compilación.
