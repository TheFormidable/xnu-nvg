// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_game_priority_pick (metal/core/nvg_game_priority.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_game_priority.h"

#include <assert.h>
#define P nvg_game_priority_pick
int main(void){uint32_t s[]={128,256,512},n[]={128,256};
 assert(P(0,1,"a",0,0)==0&&P("0",1,"a",0,0)==0&&P("yes",1,"a",0,0)==0);
 assert(P("1",1,"a",0,0)==512&&P("1",0,"a",0,0)==0&&P("all",0,"a",0,0)==512&&P("1",1,0,0,0)==512);
 assert(P("all",1,"WindowServer",0,0)==0&&P("1",1,"WindowServer",0,0)==0);
 assert(P("1",1,"a",s,3)==512&&P("1",1,"a",n,2)==0&&P("1",1,"a",s,2)==0);
 return 0;}
