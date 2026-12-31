// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fdpb_alloc (metal/video/nvg_fdpb.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_fdpb.c"

#include <assert.h>
#include <stdio.h>

/* La prueba ocupa de forma explícita las ranuras 0..3. */
_Static_assert(NVG_FDPB_SLOTS >= 4, "nvg_fdpb: se necesitan >= 4 ranuras");

int main(void)
{
    nvg_fdpb f;

    /* ---- 1) init: libro limpio y map[] todo a -1 ---- */
    nvg_fdpb_init(&f, NVG_FDPB_SLOTS);
    assert(f.nslots == NVG_FDPB_SLOTS);
    for (int i = 0; i < NVG_FDPB_REFS; i++)
        assert(f.map[i] == -1);
    for (int s = 0; s < NVG_FDPB_SLOTS; s++) {
        assert(f.refs[s] == 0);
        assert(f.held[s] == 0);
        assert(f.busy[s] == 0);
    }

    /* ---- 2) caso normal: reparto secuencial 0..N-1 y luego agotado ---- */
    for (int s = 0; s < NVG_FDPB_SLOTS; s++) {
        int got = nvg_fdpb_alloc(&f);
        assert(got == s);              /* siempre la ranura libre de menor índice */
        assert(f.busy[s] == 1);        /* alloc marca la ranura como ocupada      */
        assert(f.refs[s] == 0);        /* ... pero no toca refs ni held           */
        assert(f.held[s] == 0);
    }
    assert(nvg_fdpb_alloc(&f) == -1);  /* libro lleno: 0..N-1 todas busy */

    /* ---- 3) límite inferior: una sola ranura ---- */
    nvg_fdpb_init(&f, 1);
    assert(f.nslots == 1);
    assert(nvg_fdpb_alloc(&f) == 0);
    assert(nvg_fdpb_alloc(&f) == -1);  /* no se desborda a la ranura 1 */

    /* ---- 4) límite superior: clamp a NVG_FDPB_SLOTS ---- */
    nvg_fdpb_init(&f, NVG_FDPB_SLOTS + 7);
    assert(f.nslots == NVG_FDPB_SLOTS);
    for (int s = 0; s < NVG_FDPB_SLOTS; s++)
        assert(nvg_fdpb_alloc(&f) == s);
    assert(nvg_fdpb_alloc(&f) == -1);

    /* ---- 5) error: cero o negativo -> no hay nada que asignar ---- */
    nvg_fdpb_init(&f, 0);
    assert(f.nslots == 0);
    assert(nvg_fdpb_alloc(&f) == -1);
    nvg_fdpb_init(&f, -3);
    assert(f.nslots == -3);
    assert(nvg_fdpb_alloc(&f) == -1);

    /* ---- 6) nslots parcial: respeta el tope, no usa ranuras fuera de rango ---- */
    nvg_fdpb_init(&f, 2);
    f.busy[1] = 1;                     /* sólo la ranura 1 está ocupada */
    assert(nvg_fdpb_alloc(&f) == 0);   /* libre la menor: 0 */
    assert(f.busy[0] == 1);
    assert(nvg_fdpb_alloc(&f) == -1);  /* 0 busy + 1 busy */

    /* ---- 7) refs / held / busy: cada motivo de ocupación se salta ----
     * Estado tras cada paso (nslots = 2):
     *   refs[0]=1            -> 0 usada, 1 libre      => alloc == 1
     *   refs[0]=0            -> 0 libre, 1 busy        => alloc == 0
     *   (ambas busy)                                       => alloc == -1
     *   busy[0]=0, held[1]=1 -> 0 LIBRE, 1 retenida    => alloc == 0
     *   (0 busy de nuevo, 1 retenida)                     => alloc == -1
     *   busy[0]=0            -> 0 libre otra vez       => alloc == 0
     */
    nvg_fdpb_init(&f, 2);

    f.refs[0] = 1;
    assert(nvg_fdpb_alloc(&f) == 1);
    assert(f.busy[1] == 1);
    assert(f.refs[1] == 0 && f.held[1] == 0);

    f.refs[0] = 0;
    assert(nvg_fdpb_alloc(&f) == 0);
    assert(f.busy[0] == 1);

    assert(nvg_fdpb_alloc(&f) == -1);  /* 0 busy y 1 busy */

    f.busy[0] = 0;
    f.held[1] = 1;
    assert(nvg_fdpb_alloc(&f) == 0);   /* 0 sigue siendo la menor libre */
    assert(f.busy[0] == 1);
    assert(f.held[1] == 1);            /* held intacto */

    assert(nvg_fdpb_alloc(&f) == -1);  /* 0 busy + 1 retenida */

    f.busy[0] = 0;
    assert(nvg_fdpb_alloc(&f) == 0);   /* se libera 0 -> vuelve a salir */

    /* ---- 8) elección de la menor ranura libre con huecos en medio ---- */
    nvg_fdpb_init(&f, 4);
    f.refs[1] = 1;                     /* 1 ocupada por referencia */
    f.busy[2] = 1;                     /* 2 ocupada por busy       */
    assert(nvg_fdpb_alloc(&f) == 0);   /* menor libre: 0 */
    f.busy[0] = 1;                     /* 0 pasa a estar ocupada   */
    assert(nvg_fdpb_alloc(&f) == 3);   /* salta 1 (refs) y 2 (busy) */
    f.held[3] = 1;
    assert(nvg_fdpb_alloc(&f) == -1);  /* 0,1,2,3 todas ocupadas */

    /* ---- 9) alloc no debe tocar map[] ---- */
    nvg_fdpb_init(&f, NVG_FDPB_SLOTS);
    (void)nvg_fdpb_alloc(&f);
    for (int i = 0; i < NVG_FDPB_REFS; i++)
        assert(f.map[i] == -1);

    printf("nvg_fdpb_alloc: OK\n");
    return 0;
}
