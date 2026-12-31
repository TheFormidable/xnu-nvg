// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_game_is_game (metal/core/nvg_game_priority.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_game_priority.h"

#include <assert.h>
#define G nvg_game_is_game
int main(void){
 assert(G(1,0)==1&&G(1,"x")==1&&G(0,0)==0&&G(0,"")==0);
 assert(G(0,"public.app-category.games")==1&&G(0,"public.app-category.action-games")==1);
 assert(G(0,"public.app-category.music")==0&&G(0,"public.app-category.-games")==0&&G(0,"public.app-category.a-games")==1);
 assert(G(0,"games")==0&&G(0,"private.app-category.games")==0&&G(0,"public.app-category.gamesx")==0&&G(0,"public.app-category.")==0);
 return 0;}
