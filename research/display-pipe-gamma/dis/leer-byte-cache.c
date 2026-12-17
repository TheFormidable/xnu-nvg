#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
int main(int c,char**v){dlopen(v[1],RTLD_LAZY);uint64_t base=strtoull(v[2],0,16);
for(uint32_t i=0;i<_dyld_image_count();i++) if(!strcmp(_dyld_get_image_name(i),v[1])){uint8_t*mh=(void*)_dyld_get_image_header(i);
for(int a=3;a<c;a++){uint64_t ad=strtoull(v[a],0,16); printf("%s = %u\n",v[a],*(mh+(ad-base)));}}}
