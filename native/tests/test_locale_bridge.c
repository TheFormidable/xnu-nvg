#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <stdint.h>
#include <stdlib.h>
#include <locale.h>
#include <stddef.h>
#include <wchar.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
int *nvg_errno_location(void);
void *nvg___newlocale(int,const char*,void*),*nvg___duplocale(void*),*nvg___uselocale(void*);
void nvg___freelocale(void*);
double nvg___strtod_l(const char*,char**,void*);
long double nvg_strtold_l(const char*,char**,void*);
unsigned long nvg_wcstoul(const wchar_t*,wchar_t**,int);
unsigned long nvg___wctype_l(const char*,void*);
int nvg___iswctype_l(uint32_t,unsigned long,void*);
char *nvg___nl_langinfo_l(int,void*);
size_t nvg_mbrtowc(wchar_t*,const char*,size_t,void*);
size_t nvg_wcrtomb(char*,wchar_t,void*);
size_t nvg_mbsnrtowcs(wchar_t*,const char**,size_t,size_t,void*);
size_t nvg_wcsnrtombs(char*,const wchar_t**,size_t,size_t,void*);
void *nvg_iconv_open(const char*,const char*);
size_t nvg_iconv(void*,char**,size_t*,char**,size_t*);
int nvg_iconv_close(void*);
int main(void){
    int *e=nvg_errno_location();void *global=(void*)(intptr_t)-1;
    assert(!nvg___newlocale(0x1fbf,"en_US.UTF-8",NULL)&&*e==2);
    void *l=nvg___newlocale(0x1fbf,"C",NULL);assert(l&&nvg___duplocale(l)==l);
    assert(nvg___newlocale(0x40,"C",NULL)==l);
    assert(nvg___newlocale(0x40,"POSIX",l)==l);
    assert(!nvg___newlocale(0x41,"C",NULL)&&*e==22);
    assert(!nvg___newlocale(0x40,"en_US.UTF-8",NULL)&&*e==2);
    assert(!setenv("LC_ALL","C",1));
    assert(nvg___newlocale(0x40,"",NULL)==l);
    assert(!setenv("LC_ALL","en_US.UTF-8",1));
    assert(!nvg___newlocale(0x40,"",NULL)&&*e==2);
    assert(!unsetenv("LC_ALL"));
    struct guest_locale_view {
        void *categories[13];const uint16_t *b;const int32_t *lower,*upper;const char *names[13];
    } v;
    memcpy(&v,l,sizeof(v));
    assert(sizeof(v)==232&&v.b&&v.lower&&v.upper);
    assert(v.b['A']==0xd508&&v.b['a']==0xd608&&v.b[' ']==0x6001);
    assert(v.b[9]==0x2003&&v.b[-1]==0&&v.b[255]==0);
    assert(v.lower['A']=='a'&&v.upper['a']=='A'&&v.lower[-2]==254&&v.upper[-1]==-1);
    for(int i=0;i<13;i++)assert(!strcmp(v.names[i],"C")&&!v.categories[i]);
#if defined(__GLIBC__)
    locale_t real=newlocale(0x40,"C",NULL);assert(real);
    for(int i=-128;i<=255;i++){
        assert(v.b[i]==real->__ctype_b[i]);
        assert(v.lower[i]==real->__ctype_tolower[i]);
        assert(v.upper[i]==real->__ctype_toupper[i]);
    }
    freelocale(real);
#endif
    puts("GLIBC_C_LOCALE_LAYOUT_FIXTURE PASS: legacy LC_ALL, environment C and 384 ctype slots");
    assert(nvg___uselocale(l)==global&&nvg___uselocale(NULL)==l);
    assert(nvg___uselocale(global)==l);
    char *end;assert(nvg___strtod_l("1.25x",&end,l)==1.25&&*end=='x');
    assert(nvg_strtold_l("2.5",NULL,l)==2.5L&&nvg_wcstoul(L"ff",NULL,16)==255);
    unsigned long alpha=nvg___wctype_l("alpha",l);
    assert(alpha&&nvg___iswctype_l('A',alpha,l)&&!nvg___iswctype_l(0xe9,alpha,l));
    assert(!strcmp(nvg___nl_langinfo_l(14,l),"ANSI_X3.4-1968"));
    uint64_t state=0;wchar_t wc=0;
    assert(nvg_mbrtowc(&wc,"a",1,&state)==1&&wc=='a');
    assert(nvg_mbrtowc(&wc,"\xc3\xa9",2,&state)==(size_t)-1&&*e==84);
    char b[8]={0};assert(nvg_wcrtomb(b,L'Q',&state)==1&&b[0]=='Q');
    const char *s="abc",*orig=s;wchar_t w[4]={0};
    assert(nvg_mbsnrtowcs(NULL,&s,4,0,&state)==3&&s==orig);
    assert(nvg_mbsnrtowcs(w,&s,4,2,&state)==2&&s==orig+2);
    assert(nvg_mbsnrtowcs(w+2,&s,2,2,&state)==1&&!s&&!wcscmp(w,L"abc"));
    const wchar_t *ws=w;assert(nvg_wcsnrtombs(b,&ws,4,sizeof(b),&state)==3&&!ws&&!strcmp(b,"abc"));
    assert(nvg_iconv_open("UTF-8//IGNORE","UTF-8")==global&&*e==22);
    void *cd=nvg_iconv_open("UTF-32LE","UTF-8");assert(cd!=global);
    char utf[]="\xc3\xa9\xf0\x9f\x98\x80",out[8]={0};char *ip=utf,*op=out;
    size_t il=6,ol=3;
    assert(nvg_iconv(cd,&ip,&il,&op,&ol)==(size_t)-1&&*e==7&&il==6);
    ol=8;assert(nvg_iconv(cd,&ip,&il,&op,&ol)==0&&!il&&!ol);
    uint32_t unicode[2];memcpy(unicode,out,8);assert(unicode[0]==0xe9&&unicode[1]==0x1f600);
    char bad[]="\xff";ip=bad;il=1;op=out;ol=8;
    assert(nvg_iconv(cd,&ip,&il,&op,&ol)==(size_t)-1&&*e==84);
    assert(!nvg_iconv_close(cd)&&nvg_iconv_close(cd)==-1&&*e==9);
    nvg___freelocale(l);
    puts("LOCALE_ICONV_ABI_FIXTURE PASS: C locale handles, numeric conversion, multibyte bounds, Unicode conversion and stale handles");
}
