// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_owner_did_lock (kernel/accel/kext/nvga_lock_owner.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_lock_owner.h"

int main(void){ struct nvga_lock_owner o={0,7,9}; int a,b;
 nvga_owner_did_lock(&o,&a); assert(o.owner==&a && o.depth==1 && o.pinned==0);
 o.pinned=3; nvga_owner_did_lock(&o,&a); assert(o.owner==&a && o.depth==2 && o.pinned==3);
 nvga_owner_did_lock(&o,&b); assert(o.owner==&b && o.depth==1 && o.pinned==0); return 0;}
