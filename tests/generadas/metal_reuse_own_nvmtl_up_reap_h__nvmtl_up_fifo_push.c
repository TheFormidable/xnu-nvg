// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_up_fifo_push (metal/reuse-own/nvmtl_up_reap.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_up_reap.h"

#include <assert.h>
int main(void){
 nvmtl_up_fifo f={0}; nvmtl_up_rec a,b,c;
 nvmtl_up_rec_init(&a,0); nvmtl_up_rec_init(&b,0); nvmtl_up_rec_init(&c,0); a.next=&c; a.prev=&c;
 nvmtl_up_fifo_push(&f,&a); assert(f.head==&a&&f.tail==&a&&f.n==1&&a.linked==1&&!a.next&&!a.prev);
 nvmtl_up_fifo_push(&f,&a); assert(f.n==1&&f.tail==&a&&!a.next&&!a.prev);
 b.next=&c; nvmtl_up_fifo_push(&f,&b); assert(f.head==&a&&f.tail==&b&&a.next==&b&&b.prev==&a&&!b.next&&f.n==2&&b.linked);
 nvmtl_up_fifo_push(&f,&c); assert(f.tail==&c&&b.next==&c&&c.prev==&b&&f.head==&a&&f.n==3);
 nvmtl_up_fifo_push(&f,&a); assert(f.n==3&&f.tail==&c&&f.head==&a&&a.next==&b);
 return 0;}
