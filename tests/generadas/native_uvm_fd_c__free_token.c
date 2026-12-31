// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de free_token (native/uvm_fd.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/uvm_fd.c"

/* Prueba de free_token(): devuelve el índice libre más bajo de tokens[] o -1 si la tabla está llena.
 * Se compila justo después del #include de native/uvm_fd.c, por lo que ve tokens[], TOKENS, find() y next_id.
 * Todos los valores esperados están calculados a mano en los comentarios. */
#include <assert.h>
#include <stdio.h>

/* Deja la tabla de tokens como al arrancar el proceso: sin tokens y con next_id en su valor inicial (1). */
static void reset_tokens(void){
    for(int i=0;i<TOKENS;i++){tokens[i].id=0;tokens[i].connection=0;}
    next_id=1;
}

int main(void){
    /* 1. Tabla vacía: el primer hueco es el 0. */
    reset_tokens();
    assert(free_token()==0);

    /* 2. free_token no tiene efectos secundarios: no toca ids, conexiones ni next_id.
     *    next_id vale 1, así que tokens[0].id pasa a ser 1 y next_id a 2. */
    tokens[0].id=next_id++;            /* tokens[0].id=1, next_id=2 */
    assert(tokens[0].id==1u);
    assert(next_id==2u);
    assert(free_token()==1);           /* ocupados {0}: hueco 1 */
    assert(tokens[0].id==1u);
    assert(next_id==2u);

    /* 3. Ocupados {0,3}: el hueco más bajo sigue siendo 1 (no 4, que también está libre). */
    tokens[3].id=next_id++;            /* id=2, next_id=3 */
    assert(free_token()==1);

    /* 4. Ocupados {0,1,3}: el hueco más bajo es 2. */
    tokens[1].id=next_id++;            /* id=3, next_id=4 */
    assert(free_token()==2);

    /* 5. Ocupados {0,1,2,3}: el primer hueco es 4, justo tras el bloque contiguo. */
    tokens[2].id=next_id++;            /* id=4, next_id=5 */
    assert(free_token()==4);

    /* 6. Ocupados {0,1,2,3,4}: el primer hueco es 5. */
    tokens[4].id=next_id++;            /* id=5, next_id=6 */
    assert(free_token()==5);

    /* 7. El id 0 no es un token válido (find() también lo descarta): la entrada 5 sigue
     *    siendo un hueco aunque tenga una conexión asociada. */
    tokens[5].id=0;
    tokens[5].connection=7;
    assert(find(0)==-1);
    assert(free_token()==5);

    /* 8. Límite superior: se ocupan las TOKENS entradas con ids 6..69 (next_id arranca en 6),
     *    así que no queda hueco y free_token devuelve -1. */
    for(int i=0;i<TOKENS;i++)tokens[i].id=next_id++;   /* ids 6,7,...,69; next_id=70 */
    assert(next_id==6u+(uint32_t)TOKENS);              /* 6+64 = 70 */
    assert(tokens[0].id==6u);
    assert(tokens[4].id==10u);
    assert(tokens[5].id==11u);
    assert(tokens[TOKENS-1].id==69u);
    for(int i=0;i<TOKENS;i++)assert(tokens[i].id!=0u);
    assert(free_token()==-1);

    /* 9. find() y free_token son coherentes: cada id ocupado está en su propia entrada. */
    for(int i=0;i<TOKENS;i++)assert(find(tokens[i].id)==i);

    /* 10. Al liberar una entrada del medio, esa entrada vuelve a ser la respuesta. */
    tokens[10].id=0;
    assert(free_token()==10);

    /* 11. Y al liberar también la 0, gana el índice más bajo. */
    tokens[0].id=0;
    assert(free_token()==0);

    /* 12. Al liberar la última entrada, ese hueco se reutiliza. */
    reset_tokens();
    for(int i=0;i<TOKENS;i++)tokens[i].id=next_id++;   /* ids 1..64; next_id=65 */
    assert(next_id==1u+(uint32_t)TOKENS);              /* 1+64 = 65 */
    tokens[TOKENS-1].id=0;
    assert(free_token()==TOKENS-1);

    /* 13. Recorrido completo: pedir 64 huecos consecutivos desde una tabla vacía y comprobar
     *     que son 0..63 en orden y que los ids asignados son 64 valores distintos y no nulos. */
    reset_tokens();
    uint32_t first=next_id;                            /* 1 */
    for(int i=0;i<TOKENS;i++){
        int s=free_token();
        assert(s==i);                                  /* siempre el índice libre más bajo */
        tokens[s].id=next_id++;                        /* ids 1,2,...,64 */
    }
    assert(first==1u);
    assert(next_id==first+(uint32_t)TOKENS);           /* 1+64 = 65 */
    assert(tokens[0].id==1u);
    assert(tokens[TOKENS-1].id==(uint32_t)TOKENS);     /* 64 */
    for(int i=0;i<TOKENS;i++)
        for(int j=i+1;j<TOKENS;j++)
            assert(tokens[i].id!=tokens[j].id);        /* ids únicos */
    for(int i=0;i<TOKENS;i++)assert(find(tokens[i].id)==i);
    assert(free_token()==-1);                          /* tabla llena */

    printf("ok\n");
    return 0;
}
