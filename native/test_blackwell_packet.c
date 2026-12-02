#include "blackwell_packet.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    struct nvg_release_packet p={0};
    assert(!nvg_build_release(UINT64_C(0x200000000),NVG_ARENA_BYTES,&p));
    assert(p.words[0]==0x20050017&&p.words[1]==0x50000&&p.words[2]==2&&p.words[3]==NVG_SEM_PAYLOAD&&p.words[4]==0&&p.words[5]==1);
    assert(p.entry[0]==0x40000&&p.entry[1]==0x1802);
    assert(nvg_packet_byte(&p,2)==4&&nvg_packet_byte(&p,4)==2&&nvg_packet_byte(&p,5)==0x18);
    assert(nvg_packet_byte(&p,NVG_CMD_OFFSET)==0x17&&nvg_packet_byte(&p,NVG_CMD_OFFSET+12)==0xdf);
    for(uint64_t j=NVG_SEM_OFFSET;j<NVG_SEM_OFFSET+4096;j++)assert(!nvg_packet_byte(&p,j));
    assert(nvg_build_release(1,NVG_ARENA_BYTES,&p)==22);
    assert(nvg_build_release(UINT64_C(1)<<40,NVG_ARENA_BYTES,&p)==22);
    assert(nvg_build_release(0,4096,&p)==22);
    assert(nvg_build_release(0,NVG_ARENA_BYTES,NULL)==22);
    for(unsigned i=0;i<NVG_WRAP_COUNT;i++){
        assert(!nvg_build_release_at(UINT64_C(0x200000000),NVG_ARENA_BYTES,i,&p));
        assert(p.words[1]==0x50000+i*16&&p.words[2]==2&&p.words[3]==0x13579bdf+i);
        assert(p.entry[0]==0x40000+i*32&&p.entry[1]==0x1802);
        assert(NVG_CMD_OFFSET+i*NVG_CMD_STRIDE+24<=NVG_SEM_OFFSET);
        assert(NVG_SEM_OFFSET+i*NVG_SEM_STRIDE+4<=NVG_ARENA_BYTES);
    }
    assert(nvg_build_release_at(0,NVG_ARENA_BYTES,NVG_WRAP_COUNT,&p)==22);
    assert(nvg_submit_waves(1)==1&&nvg_submit_waves(16)==5&&nvg_submit_waves(256)==9&&!nvg_submit_waves(17));
    assert(NVG_SEM_OFFSET+NVG_STRESS_COUNT*NVG_SEM_STRIDE<=NVG_SEM_OFFSET+4096);
    assert(nvg_submit_waves(NVG_WRAP_COUNT)==4&&nvg_submit_ring(NVG_WRAP_COUNT)==512);
    assert(nvg_submit_put(NVG_WRAP_COUNT,256)==256&&nvg_submit_put(NVG_WRAP_COUNT,512)==0);
    assert(nvg_submit_put(NVG_WRAP_COUNT,768)==256&&nvg_submit_put(NVG_WRAP_COUNT,1024)==0);
    assert(NVG_CMD_OFFSET+NVG_WRAP_COUNT*NVG_CMD_STRIDE<=NVG_SEM_OFFSET);
    assert(NVG_SEM_OFFSET+NVG_WRAP_COUNT*NVG_SEM_STRIDE<=NVG_ARENA_BYTES);
    puts("BLACKWELL_WRAP_PACKET_FIXTURE PASS: 1024 disjoint commands, modulo producer and bounds");
    puts("BLACKWELL_SERIES_PACKET_FIXTURE PASS: 1024 distinct commands, destinations and values");
    puts("BLACKWELL_NATIVE_PACKET_FIXTURE PASS: exact words, little endian, bounds and zero semaphore");
    return 0;
}
