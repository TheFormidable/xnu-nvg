#ifndef NVG_BLACKWELL_PACKET_H
#define NVG_BLACKWELL_PACKET_H
#include <stdint.h>
#define NVG_ARENA_BYTES UINT64_C(0x60000)
#define NVG_CMD_OFFSET UINT64_C(0x40000)
#define NVG_SEM_OFFSET UINT64_C(0x50000)
#define NVG_SEM_PAYLOAD UINT32_C(0x13579bdf)
#define NVG_SERIES_COUNT 16u
#define NVG_STRESS_COUNT 256u
#define NVG_WRAP_COUNT 1024u
#define NVG_WRAP_RING 512u
static inline unsigned nvg_submit_waves(unsigned count){return count==1?1:count==NVG_SERIES_COUNT?5:count==NVG_STRESS_COUNT?9:count==NVG_WRAP_COUNT?4:0;}
static inline unsigned nvg_submit_ring(unsigned count){return count==NVG_WRAP_COUNT?NVG_WRAP_RING:32768u;}
static inline unsigned nvg_submit_put(unsigned count,unsigned total){return total&(nvg_submit_ring(count)-1);}
#define NVG_CMD_STRIDE 32u
#define NVG_SEM_STRIDE 16u
static inline uint32_t nvg_release_value(unsigned index){return NVG_SEM_PAYLOAD+index;}
struct nvg_release_packet {uint32_t words[6],entry[2];};
/* NVIDIA 620.70.06 clca6f.h and clc46f.h. No external packet input. */
static inline int nvg_build_release_at(uint64_t base,uint64_t bytes,unsigned index,struct nvg_release_packet *out){
    if(!out||index>=NVG_WRAP_COUNT||(base&4095)||bytes!=NVG_ARENA_BYTES||base>(UINT64_C(1)<<40)-NVG_ARENA_BYTES)return 22;
    uint64_t cmd=base+NVG_CMD_OFFSET+index*NVG_CMD_STRIDE,sem=base+NVG_SEM_OFFSET+index*NVG_SEM_STRIDE;
    *out=(struct nvg_release_packet){{0x20050017u,(uint32_t)sem,(uint32_t)(sem>>32),nvg_release_value(index),0,1},
        {(uint32_t)cmd,(uint32_t)(cmd>>32)|(6u<<10)}};
    return 0;
}
static inline int nvg_build_release(uint64_t base,uint64_t bytes,struct nvg_release_packet *out){return nvg_build_release_at(base,bytes,0,out);}
/* Full-arena expected bytes, little endian. Payload is never placed into semaphore. */
static inline uint8_t nvg_packet_byte(const struct nvg_release_packet *p,uint64_t i){
    if(i<8)return (uint8_t)(p->entry[i/4]>>(8*(i%4)));
    if(i>=NVG_CMD_OFFSET&&i<NVG_CMD_OFFSET+24){
        uint64_t j=i-NVG_CMD_OFFSET;return (uint8_t)(p->words[j/4]>>(8*(j%4)));
    }
    return 0;
}
#endif
