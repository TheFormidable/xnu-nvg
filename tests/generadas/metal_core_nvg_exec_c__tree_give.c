// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de tree_give (metal/core/nvg_exec.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

/* Prueba de tree_give() (metal/core/nvg_exec.c).
 *
 * Convención: t[node] = 1 + orden del mayor bloque libre bajo ese nodo; 0 = nodo ocupado.
 * Un nodo de profundidad d, cuando está entero, vale full_at(d) = BUDDY_LEVELS - d + 1
 *   (raíz d=0 -> 19, d=1 -> 18, d=2 -> 17, ..., hoja d=18 -> 1).
 *
 * tree_give() sólo escribe el nodo dado y reconstruye sus ancestros (tree_fix_up):
 *   - NO toca a sus descendientes;
 *   - un padre pasa a "lleno" sólo si sus dos hijos valen full-1, si no toma el máximo;
 *   - con node == 0, tree_fix_up() no entra en el bucle (while (node)), así que sólo
 *     escribe la raíz (caso de devolver el bloque entero tomado con orden BUDDY_LEVELS).
 *
 * tree_take() devuelve off = (node - ((1<<depth)-1)) * (NVG_ALLOC_BLOCK >> depth),
 * con depth el menor tal que NVG_ALLOC_BLOCK >> depth == NVG_ALLOC_MIN << order.
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

/* valor "entero" de un nodo de profundidad d */
static uint8_t full_at(uint32_t d) { return (uint8_t)(BUDDY_LEVELS - d + 1); }

static uint8_t *tree_new(int init)
{
    uint8_t *t = calloc(BUDDY_NODES, 1);
    assert(t);
    if (init) tree_init(t);
    return t;
}

/* ---- raíz de un árbol vacío: sólo se escribe la raíz, los descendientes quedan como estaban ---- */
static void test_give_root_only(void)
{
    uint8_t *t = tree_new(0);
    tree_give(t, 1);                       /* profundidad 1 */
    assert(t[1] == full_at(1));            /* 18 - 1 + 1 = 18 */
    assert(t[0] == full_at(1));            /* hijo izq 18 == full-1 de la raíz, der 0 -> max = 18 */
    for (uint32_t i = 3; i < BUDDY_NODES; i++) assert(t[i] == 0);

    t[2] = full_at(1);                     /* el hermano también entero */
    tree_give(t, 2);
    assert(t[2] == full_at(1));
    assert(t[0] == full_at(0));            /* 18 == full-1 de la raíz en ambos hijos -> 19 */
    for (uint32_t i = 3; i < BUDDY_NODES; i++) assert(t[i] == 0);

    /* node == 0: tree_fix_up() no hace nada, sólo se escribe la raíz */
    uint8_t *u = tree_new(0);
    tree_give(u, 0);
    assert(u[0] == full_at(0));            /* 19 */
    for (uint32_t i = 1; i < BUDDY_NODES; i++) assert(u[i] == 0);
    free(u); free(t);
}

/* ---- hoja: el nodo pasa a 1 y la espina hacia arriba se reconstruye ---- */
static void test_give_leaf(void)
{
    uint8_t *t = tree_new(0);
    uint32_t leaf = BUDDY_NODES - 1;       /* 524286, profundidad 18 */
    uint32_t par = (leaf - 1) / 2;         /* 262142, profundidad 17 */
    tree_give(t, leaf);
    assert(t[leaf] == full_at(BUDDY_LEVELS));   /* 18 - 18 + 1 = 1 */
    /* cada ancestro tiene a un hijo de la espina valiendo 1 y al otro 0 -> max = 1 */
    for (uint32_t n = leaf; n; n = (n - 1) / 2) assert(t[n] == 1);
    assert(t[par] == 1);
    assert(t[0] == 1);
    free(t);
}

/* ---- hermano entero: el padre se completa y la subida llega hasta la raíz ---- */
static void test_give_leaf_sibling_full(void)
{
    uint8_t *t = tree_new(1);
    uint32_t leaf = BUDDY_NODES - 1;       /* 524286, d=18 */
    uint32_t sib = leaf - 1;               /* 524285, d=18 */
    uint32_t par = (leaf - 1) / 2;         /* 262142, d=17 */
    t[leaf] = 0;                           /* ocupada */
    assert(t[sib] == full_at(BUDDY_LEVELS));   /* 1 */
    tree_give(t, leaf);
    assert(t[leaf] == 1);
    assert(t[par] == full_at(BUDDY_LEVELS - 1));   /* 18 - 17 + 1 = 2 (ambos hijos valen full-1 = 1) */
    assert(t[(par - 1) / 2] == full_at(BUDDY_LEVELS - 2));  /* d=16 -> 3 */
    assert(t[0] == full_at(0));            /* 19 */
    for (uint32_t i = 0; i < BUDDY_NODES; i++) assert(t[i] == full_at(node_depth(i)));
    free(t);
}

/* ---- nodo intermedio: se escribe él, no sus hijos; el padre toma el máximo ---- */
static void test_give_mid(void)
{
    uint8_t *t = tree_new(0);
    uint32_t n = 3;                        /* profundidad 2 */
    t[2 * n + 1] = 16;                     /* hijo izquierdo a la mitad */
    t[2 * n + 2] = 15;
    tree_give(t, n);
    assert(t[n] == full_at(2));            /* 18 - 2 + 1 = 17 */
    assert(t[7] == 16 && t[8] == 15);      /* descendientes intactos */
    assert(t[1] == 17);                    /* max(17, t[4] = 0) */
    assert(t[0] == 17);                    /* max(t[1] = 17, t[2] = 0) */
    free(t);
}

/* ---- límite: dar dos veces el mismo nodo es idempotente ---- */
static void test_give_twice(void)
{
    uint8_t *t = tree_new(1);
    uint8_t *ref = tree_new(1);
    tree_give(t, 5);                       /* ya entero: sin cambio */
    for (uint32_t i = 0; i < BUDDY_NODES; i++) assert(t[i] == ref[i]);

    uint32_t leaf = BUDDY_NODES - 1;
    t[leaf] = 0;
    tree_give(t, leaf);
    uint8_t *once = malloc(BUDDY_NODES);
    assert(once);
    memcpy(once, t, BUDDY_NODES);
    tree_give(t, leaf);
    for (uint32_t i = 0; i < BUDDY_NODES; i++) assert(t[i] == once[i]);
    free(once); free(t); free(ref);
}

/* ---- ida y vuelta con tree_take(): offsets y estado restaurados ---- */
static void test_roundtrip(void)
{
    uint8_t *t = tree_new(1);
    uint32_t node;
    uint64_t off;

    /* orden 17: bloque de NVG_ALLOC_MIN << 17 = mitad de NVG_ALLOC_BLOCK, mitad izquierda */
    assert(tree_take(t, BUDDY_LEVELS - 1, &node, &off) == 0);
    assert(node == 1 && off == 0);         /* depth 1, first = 1, off = (1-1) * (BLOCK>>1) = 0 */
    assert(t[1] == 0 && t[0] == full_at(1));       /* max(0, 18) = 18 */

    /* la otra mitad: mismo depth (1), pero node 2 -> off = (2-1) * (NVG_ALLOC_BLOCK>>1)
     *                               = NVG_ALLOC_MIN << 17  (no NVG_ALLOC_MIN) */
    assert(tree_take(t, BUDDY_LEVELS - 1, &node, &off) == 0);
    assert(node == 2);
    assert(off == ((uint64_t)NVG_ALLOC_MIN << 17));
    assert(off == (NVG_ALLOC_BLOCK >> 1));
    assert(t[2] == 0 && t[0] == 0);                /* max(0, 0) */

    /* sin espacio: error */
    assert(tree_take(t, BUDDY_LEVELS - 1, &node, &off) == -1);
    assert(tree_take(t, BUDDY_LEVELS, &node, &off) == -1);

    /* devolver: la espina se reconstruye y la tabla vuelve a tree_init */
    tree_give(t, 1);
    assert(t[1] == full_at(1) && t[0] == full_at(1));
    tree_give(t, 2);
    assert(t[2] == full_at(1) && t[0] == full_at(0));
    for (uint32_t i = 0; i < BUDDY_NODES; i++) assert(t[i] == full_at(node_depth(i)));

    /* orden 16: cuarto de bloque (NVG_ALLOC_MIN << 16), depth 2, primer nodo de ese nivel */
    assert(tree_take(t, BUDDY_LEVELS - 2, &node, &off) == 0);
    assert(node == 3 && off == 0);         /* first = (1<<2)-1 = 3, off = (3-3) * (BLOCK>>2) = 0 */
    /* t[3] ocupado; el hermano t[4] sigue libre con orden 16 -> t[4] = 17.
     * El padre (d=1, full = 18) NO está completo (l = 0 != full-1), así que toma el máximo:
     *   t[1] = max(0, 17) = 17  (orden 16, no 17)
     * La raíz (d=0, full = 19) tampoco: t[0] = max(t[1] = 17, t[2] = 18) = 18. */
    assert(t[3] == 0);
    assert(t[4] == full_at(2));            /* 17 */
    assert(t[1] == 17);
    assert(t[0] == 18);

    tree_give(t, 3);
    /* ahora t[3] = 17 y t[4] = 17: el padre sí está completo -> 18, y la raíz -> 19 */
    assert(t[3] == full_at(2));            /* 17 */
    assert(t[1] == full_at(1));            /* 18 */
    assert(t[0] == full_at(0));            /* 19 */
    for (uint32_t i = 0; i < BUDDY_NODES; i++) assert(t[i] == full_at(node_depth(i)));
    free(t);
}

/* ---- tomar el bloque entero (node 0): fix_up no hace nada ---- */
static void test_take_whole_block(void)
{
    uint8_t *t = tree_new(1);
    uint32_t node;
    uint64_t off;
    assert(tree_take(t, BUDDY_LEVELS, &node, &off) == 0);
    assert(node == 0 && off == 0);         /* depth 0, first = 0 */
    assert(t[0] == 0);                     /* la raíz queda ocupada: tree_fix_up(t, 0) es no-op */
    assert(t[1] == full_at(1) && t[2] == full_at(1));
    assert(tree_take(t, BUDDY_LEVELS - 1, &node, &off) == -1);
    free(t);
}

/* ---- caso límite: dar un nodo cuyo ancestro está ocupado recalcula ese ancestro ---- */
static void test_give_under_allocated(void)
{
    uint8_t *t = tree_new(1);
    uint32_t leaf = BUDDY_NODES - 1;       /* 524286, d=18 */
    uint32_t par = (leaf - 1) / 2;         /* 262142, d=17 */
    uint32_t gp = (par - 1) / 2;           /* 131070, d=16 */
    t[par] = 0;                            /* el padre está ocupado: el hijo nunca fue tomado */
    tree_give(t, leaf);
    assert(t[leaf] == full_at(BUDDY_LEVELS));          /* 1 */
    /* tree_give no sabe de asignaciones: reconstruye el padre desde los hijos.
     * Ambos hijos valen 1 = full-1 de d=17, así que el padre queda "lleno" (2) y
     * su marca de ocupado se pierde. */
    assert(t[par] == full_at(BUDDY_LEVELS - 1));       /* 2 */
    assert(t[gp] == full_at(BUDDY_LEVELS - 2));        /* d=16 -> 3 (hijos 262141 y 262142 valen 2) */
    free(t);
}

int main(void)
{
    test_give_root_only();
    test_give_leaf();
    test_give_leaf_sibling_full();
    test_give_mid();
    test_give_twice();
    test_roundtrip();
    test_take_whole_block();
    test_give_under_allocated();
    return 0;
}
