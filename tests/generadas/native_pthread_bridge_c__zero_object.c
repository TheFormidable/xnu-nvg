// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de zero_object (native/pthread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

#include <assert.h>
#include <string.h>

/* helper: fill n bytes with v */
static void fillb(unsigned char *b,size_t n,unsigned char v)
{
    size_t i;
    for(i=0;i<n;i++)b[i]=v;
}

int main(void)
{
    static unsigned char buf[GUEST_SIZE];
    static unsigned char big[BUCKETS];
    unsigned char one[1];
    unsigned char attr[4];
    unsigned char obj[GUEST_SIZE];
    int rc;

    /* ---- n == 0: the loop body never runs, so the answer is 1 and p is never read ---- */
    one[0]=0xFF;
    assert(zero_object(one,0)==1);
    assert(zero_object(NULL,0)==1);

    /* ---- fully zero buffers, at the small and the large end ---- */
    fillb(buf,sizeof buf,0);
    assert(zero_object(buf,1)==1);
    assert(zero_object(buf,GUEST_SIZE)==1);
    fillb(big,sizeof big,0);
    assert(zero_object(big,BUCKETS)==1);
    assert(zero_object(big,BUCKETS-1)==1);

    /* ---- a single non-zero byte anywhere makes it 0 ---- */
    fillb(buf,sizeof buf,0); buf[0]=0x01;            assert(zero_object(buf,GUEST_SIZE)==0);
    fillb(buf,sizeof buf,0); buf[1]=0x01;            assert(zero_object(buf,GUEST_SIZE)==0);
    fillb(buf,sizeof buf,0); buf[KIND_OFFSET]=0x01;  assert(zero_object(buf,GUEST_SIZE)==0);
    fillb(buf,sizeof buf,0); buf[GUEST_SIZE-2]=0x80; assert(zero_object(buf,GUEST_SIZE)==0);
    fillb(buf,sizeof buf,0); buf[GUEST_SIZE-1]=0xFF; assert(zero_object(buf,GUEST_SIZE)==0);
    fillb(big,sizeof big,0); big[BUCKETS-1]=0x01;    assert(zero_object(big,BUCKETS)==0);

    /* ---- bytes at index >= n are ignored ---- */
    fillb(buf,sizeof buf,0);
    buf[10]=0x7F;
    assert(zero_object(buf,10)==1);   /* scan stops at index 9 */
    buf[9]=0x02;
    assert(zero_object(buf,10)==0);   /* index 9 is now inside the range */
    assert(zero_object(buf,9)==1);

    /* ---- unaligned start pointer ---- */
    fillb(buf,sizeof buf,0);
    buf[3]=0x04;
    assert(zero_object(buf+4,GUEST_SIZE-4)==1);   /* covers indices 4..39, all zero */
    assert(zero_object(buf+3,GUEST_SIZE-3)==0);   /* covers index 3 == 0x04 */

    /* ---- guest object: init with the default (kind 0) leaves 40 zero bytes ---- */
    fillb(obj,sizeof obj,0xAA);
    assert(zero_object(obj,GUEST_SIZE)==0);       /* 0xAA everywhere before init */
    rc=nvg_pthread_mutex_init(obj,NULL);
    assert(rc==0);
    assert(zero_object(obj,GUEST_SIZE)==1);       /* kind 0 stored at KIND_OFFSET is 00 00 00 00 */
    assert(nvg_pthread_mutex_destroy(obj)==0);
    /* destroy writes -1 at KIND_OFFSET: 0xFF 0xFF 0xFF 0xFF (two's complement) */
    assert(zero_object(obj,GUEST_SIZE)==0);
    assert(zero_object(obj,KIND_OFFSET)==1);      /* first 16 bytes are still zero */

    /* ---- guest object: recursive attr (kind 1) puts a 1 at KIND_OFFSET ---- */
    assert(nvg_pthread_mutexattr_init(attr)==0);
    assert(nvg_pthread_mutexattr_settype(attr,1)==0);
    fillb(obj,sizeof obj,0);
    rc=nvg_pthread_mutex_init(obj,attr);
    assert(rc==0);
    assert(zero_object(obj,GUEST_SIZE)==0);
    assert(zero_object(obj,KIND_OFFSET)==1);
    assert(zero_object(obj+KIND_OFFSET,GUEST_SIZE-KIND_OFFSET)==0);
    assert(nvg_pthread_mutex_destroy(obj)==0);

    /* ---- error path: a destroyed attr (-1) is rejected and the object is untouched ---- */
    assert(nvg_pthread_mutexattr_destroy(attr)==0);
    fillb(obj,sizeof obj,0xAA);
    rc=nvg_pthread_mutex_init(obj,attr);
    assert(rc==22);
    assert(zero_object(obj,GUEST_SIZE)==0);       /* still 0xAA everywhere */

    return 0;
}
