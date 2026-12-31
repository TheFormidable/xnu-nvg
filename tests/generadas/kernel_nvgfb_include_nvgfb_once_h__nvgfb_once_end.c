// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_once_end (kernel/nvgfb/include/nvgfb_once.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_once.h"

int main(void){
 volatile uint32_t s=NVGFB_ONCE_BUSY;
 assert(nvgfb_once_end(&s)==0&&s==NVGFB_ONCE_IDLE);
 s=NVGFB_ONCE_AGAIN;assert(nvgfb_once_end(&s)==1&&s==NVGFB_ONCE_BUSY);
 assert(nvgfb_once_end(&s)==0&&s==NVGFB_ONCE_IDLE);
 return 0;}
