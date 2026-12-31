// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_copy_ticket_complete (kernel/accel/kext/nvga_copy_timeline.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_copy_timeline.h"

#include <sys/mman.h>
int main(void){ nvga_copy_timeline t={10,0}; nvga_copy_ticket_complete(&t,3); assert(t.completed==3 && t.issued==10);
 nvga_copy_ticket_complete(&t,7); assert(t.completed==7); nvga_copy_ticket_complete(&t,5); assert(t.completed==7);
 nvga_copy_timeline *p=mmap(0,16384,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0); assert(p!=MAP_FAILED); p->completed=7;
 assert(!mprotect(p,16384,PROT_READ)); nvga_copy_ticket_complete(p,7); nvga_copy_ticket_complete(p,6); assert(p->completed==7); return 0;}
