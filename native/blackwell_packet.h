#ifndef NVG_BLACKWELL_PACKET_H
#define NVG_BLACKWELL_PACKET_H
#include <stdint.h>
#define NVG_ARENA_BYTES UINT64_C(0x60000)
#define NVG_CMD_OFFSET UINT64_C(0x40000)
#define NVG_SEM_OFFSET UINT64_C(0x50000)
#define NVG_SEM_PAYLOAD UINT32_C(0x13579bdf)
#define NVG_COPY_COUNT 2u
#define NVG_VRAM_COUNT 4u
#define NVG_VRAM_BYTES UINT64_C(0x10000)
#define NVG_VRAM_DATA UINT64_C(0x1000)
static inline int nvg_is_copy(unsigned count){return count==NVG_COPY_COUNT||count==NVG_VRAM_COUNT;}
#define NVG_COPY_BYTES 16384u
#define NVG_COPY_SRC UINT64_C(0x54000)
#define NVG_COPY_DST UINT64_C(0x59000)
#define NVG_COPY_STRIDE 128u
#define NVG_SERIES_COUNT 16u
#define NVG_STRESS_COUNT 256u
#define NVG_WRAP_COUNT 1024u
#define NVG_WRAP_RING 512u
static inline unsigned nvg_submit_waves(unsigned count){return count==1?1:count==NVG_COPY_COUNT?2:count==NVG_VRAM_COUNT?4:count==NVG_SERIES_COUNT?5:count==NVG_STRESS_COUNT?9:count==NVG_WRAP_COUNT?4:0;}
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
/* Fixed CE transfer recipe. clcab5.h inherits the B0B5 methods;
 * class_engine is the opaque result of owned NV906F GET_CLASS_ENGINEID.
 * Subchannel 4 is dedicated to this experiment. */
#define NVG_COPY_WORDS 18u
struct nvg_copy_packet {uint32_t words[NVG_COPY_WORDS],entry[2];};
static inline uint32_t nvg_copy_offset(unsigned i){return i?4096u:0u;}
static inline uint32_t nvg_copy_length(unsigned i){return i?12288u:4096u;}
static inline uint8_t nvg_copy_pattern(uint64_t i){return (uint8_t)(1+(i*37u+i/251u)%255u);}
static inline uint32_t nvg_copy_header(unsigned method,unsigned count){return 0x20000000u|(count<<16)|(4u<<13)|(method>>2);}
static inline int nvg_build_copy(uint64_t base,uint64_t bytes,unsigned index,uint32_t class_engine,struct nvg_copy_packet *out){
    if(!out||!class_engine||index>=NVG_COPY_COUNT||(base&4095)||bytes!=NVG_ARENA_BYTES||base>(UINT64_C(1)<<40)-bytes)return 22;
    uint64_t src=base+NVG_COPY_SRC+nvg_copy_offset(index),dst=base+NVG_COPY_DST+nvg_copy_offset(index);
    uint64_t sem=base+NVG_SEM_OFFSET+index*NVG_SEM_STRIDE,cmd=base+NVG_CMD_OFFSET+index*NVG_COPY_STRIDE;
    uint32_t len=nvg_copy_length(index);
    *out=(struct nvg_copy_packet){{nvg_copy_header(0,1),class_engine,
        nvg_copy_header(0x400,6),(uint32_t)(src>>32),(uint32_t)src,(uint32_t)(dst>>32),(uint32_t)dst,len,len,
        nvg_copy_header(0x418,2),len,1,
        nvg_copy_header(0x240,3),(uint32_t)(sem>>32),(uint32_t)sem,nvg_release_value(index),
        nvg_copy_header(0x300,1),0x38eu},
        {(uint32_t)cmd,(uint32_t)(cmd>>32)|(NVG_COPY_WORDS<<10)}};
    return 0;
}
/* VRAM is a distinct, owned full 64 KiB VA mapping. No overlap with arena. */
static inline int nvg_build_vram_copy(uint64_t base,uint64_t bytes,uint64_t local,unsigned index,uint32_t class_engine,struct nvg_copy_packet *out){
    if(index>=NVG_VRAM_COUNT||(local&4095)||local>(UINT64_C(1)<<40)-NVG_VRAM_BYTES||
       nvg_build_copy(base,bytes,index%2,class_engine,out))return 22;
    if(local<base+bytes&&base<local+NVG_VRAM_BYTES)return 22;
    uint64_t off=nvg_copy_offset(index%2),gpu=local+NVG_VRAM_DATA+off;
    uint64_t src=index<2?base+NVG_COPY_SRC+off:gpu;
    uint64_t dst=index<2?gpu:base+NVG_COPY_DST+off;
    uint64_t sem=base+NVG_SEM_OFFSET+index*NVG_SEM_STRIDE,cmd=base+NVG_CMD_OFFSET+index*NVG_COPY_STRIDE;
    out->words[3]=(uint32_t)(src>>32);out->words[4]=(uint32_t)src;
    out->words[5]=(uint32_t)(dst>>32);out->words[6]=(uint32_t)dst;
    out->words[13]=(uint32_t)(sem>>32);out->words[14]=(uint32_t)sem;out->words[15]=nvg_release_value(index);
    out->entry[0]=(uint32_t)cmd;out->entry[1]=(uint32_t)(cmd>>32)|(NVG_COPY_WORDS<<10);
    return 0;
}
static inline uint8_t nvg_copy_packet_byte(const struct nvg_copy_packet *p,unsigned i){
    return i<NVG_COPY_WORDS*4?(uint8_t)(p->words[i/4]>>(8*(i%4))):0;
}
#endif
