/* The libgcc_s unwinder bridge (unwind_bridge.c) against a real x86-64 ELF:
 * an exception raised through the bridge from inside ELF frames reaches a
 * host C++ catch only once the ELF's .eh_frame is registered from its
 * PT_GNU_EH_FRAME. Before that the raise returns, as on a host that cannot
 * see the frames, and nothing is caught.
 *   usage: test_unwind_bridge <fixture.so> */
#include <unwind.h>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <fstream>
#include <iterator>
#include <sys/mman.h>
extern "C" {
_Unwind_Reason_Code nvg__Unwind_RaiseException(struct _Unwind_Exception *);
uintptr_t nvg__Unwind_GetDataRelBase(struct _Unwind_Context *);
uintptr_t nvg__Unwind_GetTextRelBase(struct _Unwind_Context *);
int nvg___popcountdi2(long long);
int nvg_unwind_register_image(uintptr_t,size_t,const void *,unsigned);
}
typedef int (*raise_fn)(void *);
typedef int (*entry_fn)(raise_fn,void *,volatile int *);
static int deleted;
static void cleanup(_Unwind_Reason_Code,struct _Unwind_Exception *){deleted++;}
static int raise_through_bridge(void *e){return (int)nvg__Unwind_RaiseException((struct _Unwind_Exception *)e);}
int main(int argc,char **argv){
    assert(argc==2);
    std::ifstream f(argv[1],std::ios::binary);
    std::vector<unsigned char> elf((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());
    assert(elf.size()>64&&!memcmp(elf.data(),"\177ELF\2\1",6));
    uint64_t entry,phoff;uint16_t phnum;
    memcpy(&entry,&elf[24],8);memcpy(&phoff,&elf[32],8);memcpy(&phnum,&elf[56],2);
    const unsigned char *ph=&elf[phoff];
    uint64_t span=0;
    for(unsigned i=0;i<phnum;i++){uint32_t t;uint64_t va,ms;memcpy(&t,ph+i*56,4);memcpy(&va,ph+i*56+16,8);memcpy(&ms,ph+i*56+40,8);if(t==1&&va+ms>span)span=va+ms;}
    span=(span+0xfff)&~0xfffull;
    unsigned char *base=(unsigned char *)mmap(nullptr,span,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    assert(base!=MAP_FAILED);
    for(unsigned i=0;i<phnum;i++){uint32_t t;uint64_t off,va,fs;memcpy(&t,ph+i*56,4);memcpy(&off,ph+i*56+8,8);memcpy(&va,ph+i*56+16,8);memcpy(&fs,ph+i*56+32,8);if(t==1)memcpy(base+va,&elf[off],fs);}
    assert(!mprotect(base,span,PROT_READ|PROT_EXEC));
    entry_fn run=(entry_fn)(uintptr_t)(base+entry);
    static struct _Unwind_Exception e;
    memset(&e,0,sizeof e);memcpy(&e.exception_class,"NVGTEST\0",8);e.exception_cleanup=cleanup;
    /* Not registered: the host cannot step through the ELF frames. */
    volatile int trail=0;
    int rc=run(raise_through_bridge,&e,&trail);
    assert(rc!=0&&trail==1101&&deleted==0);
    /* Bad program headers and an image without PT_GNU_EH_FRAME. */
    assert(nvg_unwind_register_image((uintptr_t)base,span,nullptr,1)==-1);
    unsigned char none[56]={0};none[0]=1;
    assert(nvg_unwind_register_image((uintptr_t)base,span,none,1)==1);
    unsigned char outside[56];memcpy(outside,ph,56);
    for(unsigned i=0;i<phnum;i++){uint32_t t;memcpy(&t,ph+i*56,4);if(t==0x6474e550u)memcpy(outside,ph+i*56,56);}
    uint64_t far=span+16;memcpy(outside+16,&far,8);
    assert(nvg_unwind_register_image((uintptr_t)base,span,outside,1)==-1);
    /* Registered: the raise unwinds both ELF frames into this catch. */
    assert(nvg_unwind_register_image((uintptr_t)base,span,ph,phnum)==0);
    assert(nvg_unwind_register_image((uintptr_t)base,span,ph,phnum)==0);   /* once */
    int caught=0;trail=0;
    try{run(raise_through_bridge,&e,&trail);}
    catch(...){caught=1;}
    assert(caught&&trail==1&&deleted==1);
    assert(nvg__Unwind_GetDataRelBase(nullptr)==0&&nvg__Unwind_GetTextRelBase(nullptr)==0);
    assert(nvg___popcountdi2(-1)==64&&nvg___popcountdi2(0x8000000000000001ll)==2);
    puts("UNWIND_BRIDGE PASS: an exception raised from ELF frames through the libgcc_s bridge is caught by host C++ once the ELF eh_frame is registered, and not before");
    return 0;
}
