/* The libgcc_s unwinder ABI (GCC_3.0 .. GCC_4.2.0) for optional ELF modules
 * that carry their own C++ runtime: libnvidia-rtcore throws and catches with
 * a statically linked libsupc++ and only imports _Unwind_* from libgcc_s.
 * Each call goes to the host unwinder (macOS libunwind; libgcc on Linux),
 * which implements the same Itanium ABI on x86-64: _Unwind_Exception and the
 * personality protocol are identical. The host only finds a module's frames
 * if its .eh_frame is registered: nvg_unwind_register_image does that from
 * the module's PT_GNU_EH_FRAME before its initialisers run. Without it, a
 * raise from the module returns _URC_END_OF_STACK and the module's own
 * terminate path runs, as it would on Linux with a broken unwinder: there is
 * no fallback that pretends an exception was caught. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <unwind.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
_Static_assert(sizeof(void*)==8,"LP64");
_Static_assert(sizeof(struct _Unwind_Exception)==32,"x86-64 Itanium _Unwind_Exception");

_Unwind_Reason_Code nvg__Unwind_RaiseException(struct _Unwind_Exception *e){return _Unwind_RaiseException(e);}
void nvg__Unwind_Resume(struct _Unwind_Exception *e){_Unwind_Resume(e);}
_Unwind_Reason_Code nvg__Unwind_Resume_or_Rethrow(struct _Unwind_Exception *e){return _Unwind_Resume_or_Rethrow(e);}
void nvg__Unwind_DeleteException(struct _Unwind_Exception *e){_Unwind_DeleteException(e);}
uintptr_t nvg__Unwind_GetLanguageSpecificData(struct _Unwind_Context *c){return (uintptr_t)_Unwind_GetLanguageSpecificData(c);}
uintptr_t nvg__Unwind_GetRegionStart(struct _Unwind_Context *c){return (uintptr_t)_Unwind_GetRegionStart(c);}
uintptr_t nvg__Unwind_GetIPInfo(struct _Unwind_Context *c,int *before){return (uintptr_t)_Unwind_GetIPInfo(c,before);}
void nvg__Unwind_SetGR(struct _Unwind_Context *c,int reg,uintptr_t value){_Unwind_SetGR(c,reg,value);}
void nvg__Unwind_SetIP(struct _Unwind_Context *c,uintptr_t value){_Unwind_SetIP(c,value);}
/* libgcc on x86-64 has no data or text base (unwind-dw2-fde-dip.c sets
 * dbase only on i386): both are 0, so a datarel or textrel encoding, which
 * x86-64 compilers do not emit, decodes the same as there. */
uintptr_t nvg__Unwind_GetDataRelBase(struct _Unwind_Context *c){(void)c;return 0;}
uintptr_t nvg__Unwind_GetTextRelBase(struct _Unwind_Context *c){(void)c;return 0;}
int nvg___popcountdi2(long long a){return __builtin_popcountll((unsigned long long)a);}
/* libgcc's 128-bit unsigned division (cuBLAS): the host compiler's own, same ABI (two 128-bit integers by value) */
unsigned __int128 nvg___udivti3(unsigned __int128 a,unsigned __int128 b){return a/b;}

/* Reads one DWARF pointer of the encodings an x86-64 eh_frame_hdr uses. */
static int read_encoded(const uint8_t **p,const uint8_t *end,uint8_t enc,uintptr_t *out){
    const uint8_t *q=*p;uintptr_t v;
    switch(enc&0x0f){
        case 0x03:{uint32_t x;if(end-q<4)return -1;memcpy(&x,q,4);v=x;q+=4;break;}
        case 0x0b:{int32_t x;if(end-q<4)return -1;memcpy(&x,q,4);v=(uintptr_t)(intptr_t)x;q+=4;break;}
        case 0x04:case 0x0c:{uint64_t x;if(end-q<8)return -1;memcpy(&x,q,8);v=(uintptr_t)x;q+=8;break;}
        default:return -1;
    }
    switch(enc&0x70){
        case 0x00:break;
        case 0x10:v+=(uintptr_t)*p;break;
        default:return -1;
    }
    if(enc&0x80)return -1;   /* indirect: not used by an eh_frame_hdr */
    *p=q;*out=v;return 0;
}
enum { IMAGES=8 };
static struct {uintptr_t base,eh_frame;} images[IMAGES];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
/* Finds the image's .eh_frame from PT_GNU_EH_FRAME (eh_frame_hdr) and hands
 * it to the host unwinder. 0 registered (or already), 1 the image has no
 * PT_GNU_EH_FRAME, -1 refused (malformed, out of the image, no host API). */
int nvg_unwind_register_image(uintptr_t base,size_t span,const void *phdr,unsigned phnum){
    if(!base||!span||!phdr||!phnum||phnum>64)return -1;
    const uint8_t *ph=phdr;uintptr_t hdr=0;size_t hdr_size=0;
    for(unsigned i=0;i<phnum;i++){
        uint32_t type;uint64_t vaddr,memsz;
        memcpy(&type,ph+i*56,4);memcpy(&vaddr,ph+i*56+16,8);memcpy(&memsz,ph+i*56+40,8);
        if(type==0x6474e550u){
            if(vaddr>=span||memsz<8||memsz>span-vaddr)return -1;
            hdr=base+(uintptr_t)vaddr;hdr_size=(size_t)memsz;
        }
    }
    if(!hdr)return 1;
    const uint8_t *p=(const uint8_t *)hdr,*end=p+hdr_size;
    if(p[0]!=1)return -1;
    uint8_t enc=p[1];p+=4;
    uintptr_t eh_frame;
    if(read_encoded(&p,end,enc,&eh_frame)||eh_frame<base||eh_frame>=base+span)return -1;
    pthread_mutex_lock(&lock);
    int rc=-1,slot=-1;
    for(int i=0;i<IMAGES;i++){
        if(images[i].base==base){rc=images[i].eh_frame==eh_frame?0:-1;slot=-2;break;}
        if(!images[i].base&&slot==-1)slot=i;
    }
    if(slot>=0){
#ifdef __APPLE__
        /* LLVM libunwind: registers every FDE of a whole section (macOS 13+). */
        void (*add)(uintptr_t)=(void (*)(uintptr_t))dlsym(RTLD_DEFAULT,"__unw_add_dynamic_eh_frame_section");
#else
        /* libgcc: __register_frame takes the whole section. */
        void (*add)(uintptr_t)=(void (*)(uintptr_t))dlsym(RTLD_DEFAULT,"__register_frame");
#endif
        if(add){add(eh_frame);images[slot].base=base;images[slot].eh_frame=eh_frame;rc=0;}
        else fprintf(stderr,"NVG_UNWIND_REFUSED no host frame registration API\n");
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
