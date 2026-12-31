// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvggl_extra_refused (gl/gld/nvggl/nvggl_extra.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gl/gld/nvggl/nvggl_extra.h"

int main(void){
 assert(nvggl_extra_refused("glNamedFramebufferTexture")==1);
 assert(nvggl_extra_refused("glDebugMessageCallback")==1);
 assert(nvggl_extra_refused("glImportMemoryFdEXT")==1);
 assert(nvggl_extra_refused("glBufferStorage")==0);
 assert(nvggl_extra_refused("")==0);
 return 0;}
