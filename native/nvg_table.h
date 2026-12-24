#ifndef NVG_TABLE_H
#define NVG_TABLE_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* vfd's per-client tables that grow (Isaac 17-dic: reject only what the reference rejects; the reference has no table of
 * its own between NVIDIA's code and RM). A table is allocated on first use with room for its whole cap (zero pages until
 * touched) and loops stop at its high-water mark: entries keep their address. The first entry whose 32-bit key is 0 is
 * taken; cap: none left (the caller answers ENOSPC) or no memory. */
static inline unsigned lt_slot(void **tab,unsigned *hw,size_t elem,unsigned cap,size_t key_off){
    if(!*tab&&!(*tab=calloc(cap,elem)))return cap;
    unsigned k=0;
    for(;k<*hw;k++){uint32_t v;memcpy(&v,(const char *)*tab+(size_t)k*elem+key_off,4);if(!v)break;}
    if(k>=cap)return cap;
    if(k>=*hw)*hw=k+1;
    return k;
}

/* Caps far past anything one client was seen to hold: No Man's Sky kept 16380 RM allocations live (reinicio24) and the
 * old 16384 turned every later allocation, system memory too, into ENOSPC. */
#define DISCOVERY_HEAP_EXTRA_MAX (1u<<18)
#define DISCOVERY_SPARSE_BIND_MAX (1u<<18)   /* WindowServer passed 256 after Cmd+Tab (17-dic) */
#define DISCOVERY_GENERIC_MAX (1u<<18)
#endif
